using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using Aero;
using Aero.PipeLine;
using DelsysAPI.Components;
using DelsysAPI.Components.TrignoRf;
using DelsysAPI.DelsysDevices;
using DelsysAPI.Exceptions;
using DelsysAPI.Pipelines;
using DelsysAPI.Transforms;
using DelsysAPI.Utils;

namespace DelsysApiBridge;

/// <summary>The base and its sensors, as the library of Delsys shows them. Every call of that library is
/// here.</summary>
internal sealed class BaseStation
{
    /// <summary>How often the search for sensors is tried.</summary>
    private const int ScanTries = 3;

    /// <summary>Pause before the next try.</summary>
    private static readonly TimeSpan ScanPause = TimeSpan.FromSeconds(1);

    /// <summary>Pause while there is no data: a radio frame comes every 13.5 ms.</summary>
    private static readonly TimeSpan DataPause = TimeSpan.FromMilliseconds(1);

    /// <summary>Longest wait until the library says that the data is off [ms].</summary>
    private const long StopTime = 2000;

    /// <summary>The library must say for so long that the data is off, before it counts [ms].</summary>
    private const long EndTime = 500;

    /// <summary>The state of the library while the data is on.</summary>
    private const string Running = "Running";

    /// <summary>The states of the library when it can start.</summary>
    private static readonly string[] Prepared = { "Armed", "Ready" };

    /// <summary>The library of Delsys.</summary>
    private readonly AeroPy _aero = new();

    /// <summary>Gets the data.</summary>
    private readonly Connection _connection;

    /// <summary>The key and the licence, from Connect() on.</summary>
    private Credentials? _credentials;

    /// <summary>The same base, for what AeroPy does not show. Null: the library does not give it.</summary>
    private Pipeline? _pipeline;

    /// <summary>The place of each channel in a message.</summary>
    private Dictionary<Guid, int> _places = new();

    /// <summary>After a start the data waits for the start trigger.</summary>
    private bool _hasStartTrigger;

    /// <summary>The data is wanted.</summary>
    private volatile bool _isOn;

    /// <summary>Takes the data out of the library while it is on.</summary>
    private Task _reading = Task.CompletedTask;

    /// <summary>Pair() waits for a person.</summary>
    private volatile bool _isPairing;

    /// <summary>Nobody wants Pair() any more.</summary>
    private volatile bool _isPairCancelled;

    /// <summary>Makes a base that is not connected.</summary>
    /// <param name="connection">Gets the data.</param>
    public BaseStation(Connection connection)
    {
        _connection = connection;
    }

    /// <summary>True after Connect(): then End() is needed.</summary>
    public bool IsFound { get; private set; }

    // --- requests ---------------------------------------------------------------------------------------------------

    /// <summary>Finds the base and all of its sensors.</summary>
    /// <param name="keyFile">Name of the file with the key.</param>
    /// <param name="licenseFile">Name of the file with the licence.</param>
    /// <returns>The answer.</returns>
    public async Task<MessageWriter> Connect(string keyFile, string licenseFile)
    {
        try
        {
            _credentials = new Credentials(keyFile, licenseFile);
        }
        catch (Exception failure)
            when (failure is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            // The name of the error is enough: its text could have a piece of the files.
            return new MessageWriter(MessageKind.Failed)
                .Byte((byte)FailedReason.Credentials)
                .Text("The key or the licence cannot be read (" + failure.GetType().Name + ").");
        }
        _aero.ValidateBase(_credentials.Key, _credentials.License);
        if (PipelineController.Instance.PipelineIds.Count > 0)
        {
            _pipeline = PipelineController.Instance.PipelineIds[0];
        }
        await Scan();
        IsFound = true;

        Dictionary<string, string> about = OrElse(About, new Dictionary<string, string>());
        string receiver = OrElse(_aero.GetTrignoReceiverType, "");
        string name = ValueOf(about, "Hardware Name");
        string serial = ValueOf(about, "Centro ID");
        List<SensorTrignoRf> sensors = Components().OfType<SensorTrignoRf>().Where(IsNumbered).ToList();
        MessageWriter answer = new MessageWriter(MessageKind.Base)
            .Text(typeof(AeroPy).Assembly.GetName().Version?.ToString())
            .Text(name.Length > 0 ? name : receiver)
            .Text(serial.Length > 0 ? serial : ValueOf(about, "Dongle ID"))
            .Byte((byte)KindOf(about, receiver))
            .Number(sensors.Count);
        foreach (SensorTrignoRf sensor in sensors)
        {
            answer
                .Number(Convert.ToInt32(sensor.PairNumber))
                .Text(sensor.FriendlyName)
                .Text(sensor.Properties.Sid.ToString())
                .Text(sensor.Configuration.ModeString)
                .Texts(sensor.Configuration.SampleModes.Select(mode => mode.ToString()).ToList());
        }
        return answer;
    }

    /// <summary>Pairs one sensor. Only once for each program: the wait can be cancelled only once.</summary>
    /// <param name="number">The number that it gets.</param>
    /// <param name="replace">True: take the number away from the sensor that has it.</param>
    /// <returns>The answer.</returns>
    public async Task<MessageWriter> Pair(int number, bool replace)
    {
        if (replace)
        {
            Pipeline pipeline = _pipeline
                ?? throw new InvalidOperationException("The library does not let a sensor be replaced here.");
            foreach (SensorTrignoRf old in pipeline.TrignoRfManager.Components
                .Where(sensor => Convert.ToInt32(sensor.PairNumber) == number).ToList())
            {
                pipeline.TrignoRfManager.RemoveTrignoComponent(old);
            }
        }

        bool isPaired = false;
        _isPairing = true;
        try
        {
            if (!_isPairCancelled)
            {
                Task<bool> pairing = _aero.PairSensor(number);
                if (_isPairCancelled)
                {
                    _aero.CancelPair();  // it was too early for CancelPair() below
                }
                isPaired = await pairing;
            }
        }
        catch (OperationCanceledException)
        {
            // No document says whether a wait that is cancelled gives false, or throws this.
        }
        _isPairing = false;
        return new MessageWriter(MessageKind.Paired).Flag(isPaired);
    }

    /// <summary>Ends the wait of Pair(), from any thread, also before it has begun. It never throws.</summary>
    public void CancelPair()
    {
        _isPairCancelled = true;
        if (_isPairing)
        {
            OrElse(() => { _aero.CancelPair(); return true; }, false);
        }
    }

    /// <summary>Gets the sensors ready to start.</summary>
    /// <param name="request">What the base must do.</param>
    /// <returns>The answer.</returns>
    public MessageWriter Prepare(PrepareRequest request)
    {
        Component[] all = Components();
        foreach ((int number, _) in request.Sensors)
        {
            _aero.SelectSensor(IndexOf(all, number));
        }
        foreach ((int number, string mode) in request.Sensors.Where(sensor => sensor.Mode.Length > 0))
        {
            _aero.SetSampleMode(IndexOf(all, number), mode);
        }
        if (request.Inputs.Count > 0)
        {
            _aero.SetAnalogInputConfig((byte)request.Inputs.Count, request.IsMicrophone);
            for (int i = 0; i < request.Inputs.Count; ++i)
            {
                _aero.SetAnalogInputChannel((byte)(i + 1), request.Inputs[i].Name, request.Inputs[i].Range);
            }
            _aero.ApplyAnalogInputSettings();
        }
        Configure(request);
        _hasStartTrigger = request.StartTrigger;

        all = Components();  // again: now the analog inputs are in it
        _places = new Dictionary<Guid, int>();
        MessageWriter answer = new MessageWriter(MessageKind.Ready).Number(request.Sensors.Count);
        foreach ((int number, _) in request.Sensors)
        {
            var sensor = (SensorTrignoRf)all[IndexOf(all, number)];
            answer.Number(number).Text(sensor.Configuration.ModeString).Number(sensor.TrignoChannels.Count);
            foreach (var channel in sensor.TrignoChannels)
            {
                _places.Add(channel.Id, _places.Count);
                answer
                    .Text(channel.Name)
                    .Text(channel.Type.ToString())
                    .Text(channel.Unit.ToString())
                    .Real(Convert.ToDouble(channel.SampleRate))
                    .Real(Convert.ToDouble(channel.FrameInterval))
                    .Flag(channel.IsEnabled);
            }
        }
        WriteAnalogInputs(answer, all, request.Inputs.Count > 0);
        return answer;
    }

    /// <summary>Turns the data on.</summary>
    public void Start()
    {
        TakeRest();
        _aero.Start(true);  // true: the values come with their times
        string state = _aero.GetPipelineState();
        if (state != Running && !_hasStartTrigger)  // it does not throw when it is not ready
        {
            throw new InvalidOperationException("The data does not start: the state is '" + state + "'.");
        }
        _isOn = true;
        _reading = Task.Factory.StartNew(Read, TaskCreationOptions.LongRunning);
    }

    /// <summary>Turns the data off.</summary>
    /// <returns>Ends when no more data comes.</returns>
    public async Task Stop()
    {
        bool wasOn = _isOn;
        _isOn = false;
        await _reading;
        if (wasOn || _aero.GetPipelineState() == Running)  // it can go on after an error in Read()
        {
            _aero.Stop();
            long until = Environment.TickCount64 + StopTime;
            while (_aero.GetPipelineState() == Running && Environment.TickCount64 < until)
            {
                await Task.Delay(DataPause);
            }
            TakeRest();
        }
    }

    /// <summary>Stops everything, so that the base is free for the next program. It never throws.</summary>
    /// <returns>Ends when the base is free.</returns>
    public async Task End()
    {
        try
        {
            await Stop();
            if (_aero.GetPipelineState() == "Armed")
            {
                _aero.ResetPipeline();  // only in this state
            }
            if (_pipeline != null)
            {
                PipelineController.Instance.RemovePipeline(0);
            }
        }
        catch (Exception)
        {
            // Nobody is there any more who could hear it.
        }
    }

    /// <summary>Writes an error for the C++ library.</summary>
    /// <param name="failure">The error.</param>
    /// <param name="kind">Failed for the answer to a request, DataFailed for an error in the data.</param>
    /// <returns>The message, without the key and the licence.</returns>
    public MessageWriter Failed(Exception failure, MessageKind kind = MessageKind.Failed)
    {
        string text = "";
        for (Exception? one = failure; one != null; one = one.InnerException)
        {
            if (one is BaseDetectionFailedException)
            {
                return new MessageWriter(kind)
                    .Byte((byte)FailedReason.NoBase)
                    .Text("No base was found. Is it on and at the USB port, may this user open it, and is no other "
                        + "program using it?");
            }
            text += (text.Length > 0 ? "; " : "") + one.GetType().Name + ": " + one.Message;
        }
        return new MessageWriter(kind)
            .Byte((byte)FailedReason.Other)
            .Text(_credentials == null ? failure.GetType().Name : _credentials.Hide(text));
    }

    // --- parts of the requests -------------------------------------------------------------------------------------

    /// <summary>Asks the library for something that is only good to know.</summary>
    /// <typeparam name="T">What it is.</typeparam>
    /// <param name="ask">Asks for it.</param>
    /// <param name="otherwise">What counts when it cannot say it.</param>
    /// <returns>The answer.</returns>
    private static T OrElse<T>(Func<T> ask, T otherwise)
    {
        try
        {
            return ask() ?? otherwise;
        }
        catch (Exception)
        {
            return otherwise;
        }
    }

    /// <summary>Finds a word in what the library says about something.</summary>
    /// <param name="about">What it says.</param>
    /// <param name="name">The name of the word.</param>
    /// <returns>The word, or an empty text.</returns>
    private static string ValueOf(Dictionary<string, string> about, string name)
    {
        return about.TryGetValue(name, out string? value) ? value ?? "" : "";
    }

    /// <summary>Finds out which kind of base it is.</summary>
    /// <param name="about">What the library says about it.</param>
    /// <param name="receiver">Its kind in the words of AeroPy; can be empty.</param>
    /// <returns>The kind.</returns>
    private static BaseKind KindOf(Dictionary<string, string> about, string receiver)
    {
        if (about.ContainsKey("Centro ID") || receiver.Contains("Centro"))
        {
            return BaseKind.Centro;
        }
        return about.ContainsKey("Dongle ID") || receiver.Contains("Lite") ? BaseKind.Lite : BaseKind.Other;
    }

    /// <summary>Says whether a sensor was paired with a number: the analog inputs have none.</summary>
    /// <param name="sensor">The sensor.</param>
    /// <returns>True when it has one.</returns>
    private static bool IsNumbered(SensorTrignoRf sensor)
    {
        return Convert.ToInt32(sensor.PairNumber) > 0;
    }

    /// <summary>Finds a sensor by its number.</summary>
    /// <param name="all">What the library has.</param>
    /// <param name="number">The number.</param>
    /// <returns>Its place, which the calls of AeroPy want.</returns>
    private static int IndexOf(Component[] all, int number)
    {
        int index = Array.FindIndex(
            all, one => one is SensorTrignoRf sensor && Convert.ToInt32(sensor.PairNumber) == number);
        return index >= 0
            ? index
            : throw new InvalidOperationException("Sensor " + number + " is not there any more.");
    }

    /// <summary>What the library says about the base.</summary>
    /// <returns>Names and words.</returns>
    private Dictionary<string, string> About()
    {
        Dictionary<string, string> words = new();
        if (_pipeline != null)
        {
            foreach (var word in _pipeline.DataSourceInfo[SourceType.TRIGNO_RF][0])
            {
                words[word.Key] = word.Value;
            }
        }
        return words;
    }

    /// <summary>All that the library has found, and the analog inputs when they are on.</summary>
    /// <returns>The sensors. Their places are what the calls of AeroPy want.</returns>
    private Component[] Components()
    {
        return _aero.GetSensors() ?? Array.Empty<Component>();
    }

    /// <summary>Looks for all sensors.</summary>
    /// <returns>Ends when all are found.</returns>
    private async Task Scan()
    {
        for (int i = 1; ; ++i)
        {
            try
            {
                await _aero.ScanSensors();
                return;
            }
            catch (Exception) when (i < ScanTries)
            {
                await Task.Delay(ScanPause);
            }
        }
    }

    /// <summary>Gets the library ready to start.</summary>
    /// <param name="request">What the base must do.</param>
    private void Configure(PrepareRequest request)
    {
        Transform raw = _aero.CreateTransform("RawData");
        if (request.UsesSockets)
        {
            for (int i = 0; i < request.Lines.Length; ++i)  // the place is the number that the library has for the line
            {
                SocketLine line = request.Lines[i];
                _aero.SetTrigger(line.IsEnabled, line.Socket, line.Is5Volts, line.IsRising, (byte)i);
            }
            // Also when it is off: without a rate the library refuses all.
            _aero.SetSyncOutput(
                request.Sync.IsEnabled, request.Sync.Socket, request.Sync.Is5Volts, (uint)request.SyncRate);
            _aero.Configure(raw, request.Throughput);
        }
        else
        {
            _aero.Configure(null, raw, request.Throughput, request.StartTrigger, request.StopTrigger);
        }
        string state = _aero.GetPipelineState();
        if (!_aero.IsPipelineConfigured() && !Prepared.Contains(state))
        {
            throw new InvalidOperationException("The sensors do not get ready: the state is '" + state + "'.");
        }
    }

    /// <summary>Writes the channels of the analog inputs.</summary>
    /// <param name="answer">Gets them.</param>
    /// <param name="all">What the library has.</param>
    /// <param name="isUsed">False: there are none.</param>
    private void WriteAnalogInputs(MessageWriter answer, Component[] all, bool isUsed)
    {
        // No document says which class they have. They are no sensor with a number.
        List<Dictionary<string, string>> channels = Enumerable.Range(0, isUsed ? all.Length : 0)
            .Where(i => all[i] is not SensorTrignoRf sensor || !IsNumbered(sensor))
            .SelectMany(i => _aero.GetSensorChannelInfo(i))
            .ToList();
        answer.Number(channels.Count);
        foreach (Dictionary<string, string> channel in channels)
        {
            _places.Add(Guid.Parse(ValueOf(channel, "Guid")), _places.Count);
            double.TryParse(
                ValueOf(channel, "Sample Rate"), NumberStyles.Float, CultureInfo.InvariantCulture, out double rate);
            answer
                .Text(ValueOf(channel, "Name"))
                .Text(ValueOf(channel, "Type"))
                .Text(ValueOf(channel, "Unit"))
                .Real(rate)
                .Real(0)
                .Flag(ValueOf(channel, "Enabled") == "True");
        }
    }

    // --- the data --------------------------------------------------------------------------------------------------

    /// <summary>Throws away what the library still holds: at the next start it would come first.</summary>
    private void TakeRest()
    {
        while (_aero.CheckYTDataQueue())
        {
            _aero.PollYTData();
        }
    }

    /// <summary>Gives the data to the C++ library while it is wanted, in a thread of its own.</summary>
    private void Read()
    {
        long lastSign = Environment.TickCount64;
        try
        {
            while (_isOn)
            {
                if (_aero.CheckYTDataQueue())
                {
                    Give(_aero.PollYTData());
                    lastSign = Environment.TickCount64;
                    continue;
                }
                if (_aero.GetPipelineState() == Running || (_hasStartTrigger && _aero.IsWaitingForStartTrigger()))
                {
                    lastSign = Environment.TickCount64;
                }
                else if (Environment.TickCount64 - lastSign > EndTime)
                {
                    _isOn = false;  // the stop trigger has come, or the base is gone
                    _connection.Send(new MessageWriter(MessageKind.Stopped));
                }
                Thread.Sleep(DataPause);
            }
        }
        catch (Exception failure)
        {
            _isOn = false;
            _connection.Send(Failed(failure, MessageKind.DataFailed));
        }
    }

    /// <summary>Gives what has come at once to the C++ library.</summary>
    /// <param name="data">For each channel its values with their times; it can be several radio frames.</param>
    private void Give(Dictionary<Guid, List<(double Time, double Value)>> data)
    {
        List<(double Time, double Value)>[] channels = new List<(double, double)>[_places.Count];
        Array.Fill(channels, new List<(double, double)>());
        foreach ((Guid id, List<(double, double)> values) in data)
        {
            if (_places.TryGetValue(id, out int place))
            {
                channels[place] = values;
            }
        }
        if (channels.All(values => values.Count == 0))
        {
            return;
        }

        MessageWriter frame = new MessageWriter(MessageKind.Frame).Number(channels.Length);
        foreach (List<(double Time, double Value)> values in channels)
        {
            frame.Real(values.Count > 0 ? values[0].Time : double.NaN).Number(values.Count);
            foreach ((_, double value) in values)
            {
                frame.Real(value);
            }
        }
        _connection.Send(frame);
    }
}
