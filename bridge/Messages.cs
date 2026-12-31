// What the bridge and the C++ library say to each other. src/messages.hpp is the other side of this file, and explains
// the bytes. When one of them changes, change both, and count ProtocolVersion up.

using System;
using System.Buffers.Binary;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace DelsysApiBridge;

/// <summary>The kinds of messages. src/messages.hpp says what is in each one.</summary>
internal enum MessageKind : byte
{
    /// <summary>To the library: the bridge runs.</summary>
    Hello = 1,

    /// <summary>To the library: the base and its sensors.</summary>
    Base = 2,

    /// <summary>To the library: the sensors are ready to start.</summary>
    Ready = 3,

    /// <summary>To the library: started, or stopped.</summary>
    Done = 4,

    /// <summary>To the library: a request did not work.</summary>
    Failed = 5,

    /// <summary>To the library: data.</summary>
    Frame = 6,

    /// <summary>To the library: the data has ended by itself.</summary>
    Stopped = 7,

    /// <summary>To the library: the data cannot be read any more.</summary>
    DataFailed = 8,

    /// <summary>To the library: a sensor is paired, or none came.</summary>
    Paired = 9,

    /// <summary>From the library: find the base and its sensors.</summary>
    Connect = 65,

    /// <summary>From the library: use these sensors with these modes.</summary>
    Prepare = 66,

    /// <summary>From the library: data on.</summary>
    Start = 67,

    /// <summary>From the library: data off.</summary>
    Stop = 68,

    /// <summary>From the library: pair one sensor.</summary>
    Pair = 69,

    /// <summary>From the library: end the wait of Pair, which is answered then.</summary>
    CancelPair = 70,
}

/// <summary>Why something did not work.</summary>
internal enum FailedReason : byte
{
    /// <summary>See the text.</summary>
    Other = 0,

    /// <summary>There is no base.</summary>
    NoBase = 1,

    /// <summary>The key or the licence cannot be read.</summary>
    Credentials = 2,
}

/// <summary>The kinds of bases that can do different things.</summary>
internal enum BaseKind : byte
{
    /// <summary>A base station, or one that is not known.</summary>
    Other = 0,

    /// <summary>Trigno Centro.</summary>
    Centro = 1,

    /// <summary>Trigno Lite, the USB stick.</summary>
    Lite = 2,
}

/// <summary>What one socket of a Trigno Centro does.</summary>
/// <param name="IsEnabled">It is used.</param>
/// <param name="Socket">Its number, 1 to 4.</param>
/// <param name="Is5Volts">True for 5 V, false for 3.3 V.</param>
/// <param name="IsRising">True for the rising edge.</param>
internal sealed record SocketLine(bool IsEnabled, byte Socket, bool Is5Volts, bool IsRising);

/// <summary>What the base must do.</summary>
/// <param name="Throughput">Radio frames that come together.</param>
/// <param name="StartTrigger">The data waits for the start trigger.</param>
/// <param name="StopTrigger">The stop trigger ends the data.</param>
/// <param name="UsesSockets">True: set the sockets of a Centro as Lines and Sync say.</param>
/// <param name="Lines">Start input, start output, stop input, stop output.</param>
/// <param name="Sync">The sync output; its edge does not count.</param>
/// <param name="SyncRate">Of the sync output [Hz].</param>
/// <param name="IsMicrophone">The analog input is the one for a microphone.</param>
/// <param name="Inputs">For each analog input its name, and the number of its range.</param>
/// <param name="Sensors">For each sensor its number, and its mode; an empty text keeps it.</param>
internal sealed record PrepareRequest(
    int Throughput,
    bool StartTrigger,
    bool StopTrigger,
    bool UsesSockets,
    SocketLine[] Lines,
    SocketLine Sync,
    int SyncRate,
    bool IsMicrophone,
    List<(string Name, byte Range)> Inputs,
    List<(int Number, string Mode)> Sensors);

/// <summary>Writes one message.</summary>
internal sealed class MessageWriter
{
    /// <summary>Both sides must have the same.</summary>
    public const int ProtocolVersion = 6;

    /// <summary>The kind and the values, without the length.</summary>
    private readonly MemoryStream _values = new();

    /// <summary>Begins a message.</summary>
    /// <param name="kind">Its kind.</param>
    public MessageWriter(MessageKind kind)
    {
        _values.WriteByte((byte)kind);
    }

    /// <summary>Adds one byte.</summary>
    /// <param name="value">The byte.</param>
    /// <returns>This writer.</returns>
    public MessageWriter Byte(byte value)
    {
        _values.WriteByte(value);
        return this;
    }

    /// <summary>Adds a yes or a no.</summary>
    /// <param name="value">The value.</param>
    /// <returns>This writer.</returns>
    public MessageWriter Flag(bool value)
    {
        return Byte(value ? (byte)1 : (byte)0);
    }

    /// <summary>Adds a whole number, or the length of a list.</summary>
    /// <param name="value">The number.</param>
    /// <returns>This writer.</returns>
    public MessageWriter Number(int value)
    {
        Span<byte> bytes = stackalloc byte[sizeof(int)];
        BinaryPrimitives.WriteInt32LittleEndian(bytes, value);
        _values.Write(bytes);
        return this;
    }

    /// <summary>Adds a number with a comma.</summary>
    /// <param name="value">The number.</param>
    /// <returns>This writer.</returns>
    public MessageWriter Real(double value)
    {
        Span<byte> bytes = stackalloc byte[sizeof(double)];
        BinaryPrimitives.WriteDoubleLittleEndian(bytes, value);
        _values.Write(bytes);
        return this;
    }

    /// <summary>Adds a text.</summary>
    /// <param name="value">The text; null counts as an empty one.</param>
    /// <returns>This writer.</returns>
    public MessageWriter Text(string? value)
    {
        byte[] bytes = Encoding.UTF8.GetBytes(value ?? "");
        Number(bytes.Length);
        _values.Write(bytes);
        return this;
    }

    /// <summary>Adds a list of texts.</summary>
    /// <param name="values">The texts.</param>
    /// <returns>This writer.</returns>
    public MessageWriter Texts(ICollection<string> values)
    {
        Number(values.Count);
        foreach (string value in values)
        {
            Text(value);
        }
        return this;
    }

    /// <summary>Ends the message.</summary>
    /// <returns>All of its bytes, with the length in front.</returns>
    public byte[] Finish()
    {
        byte[] values = _values.ToArray();
        byte[] message = new byte[sizeof(int) + values.Length];
        BinaryPrimitives.WriteInt32LittleEndian(message, values.Length);
        values.CopyTo(message, sizeof(int));
        return message;
    }
}

/// <summary>Reads one message. One that is too short throws.</summary>
internal sealed class MessageReader
{
    /// <summary>The kind and the values.</summary>
    private readonly byte[] _message;

    /// <summary>Where the next value begins.</summary>
    private int _position = 1;

    /// <summary>Begins to read.</summary>
    /// <param name="message">The kind and the values, without the length in front.</param>
    public MessageReader(byte[] message)
    {
        _message = message;
    }

    /// <summary>The kind of the message.</summary>
    public MessageKind Kind => (MessageKind)_message[0];

    /// <summary>Reads one byte.</summary>
    /// <returns>The byte.</returns>
    public byte Byte()
    {
        return _message[_position++];
    }

    /// <summary>Reads a yes or a no.</summary>
    /// <returns>True for yes.</returns>
    public bool Flag()
    {
        return Byte() != 0;
    }

    /// <summary>Reads a whole number, or the length of a list.</summary>
    /// <returns>The number.</returns>
    public int Number()
    {
        int value = BinaryPrimitives.ReadInt32LittleEndian(_message.AsSpan(_position, sizeof(int)));
        _position += sizeof(int);
        return value;
    }

    /// <summary>Reads a text.</summary>
    /// <returns>The text.</returns>
    public string Text()
    {
        int size = Number();
        string value = Encoding.UTF8.GetString(_message, _position, size);
        _position += size;
        return value;
    }

    /// <summary>Reads the values of a Prepare message.</summary>
    /// <returns>The request.</returns>
    public PrepareRequest Prepare()
    {
        // The parts are read in the order in which they stand here.
        return new PrepareRequest(
            Throughput: Number(),
            StartTrigger: Flag(),
            StopTrigger: Flag(),
            UsesSockets: Flag(),
            Lines: new[] { Line(), Line(), Line(), Line() },
            Sync: Line(),
            SyncRate: Number(),
            IsMicrophone: Flag(),
            Inputs: List(() => (Text(), Byte())),
            Sensors: List(() => (Number(), Text())));
    }

    /// <summary>Reads a list.</summary>
    /// <typeparam name="T">What is in it.</typeparam>
    /// <param name="read">Reads one entry.</param>
    /// <returns>The entries.</returns>
    private List<T> List<T>(Func<T> read)
    {
        List<T> entries = new();
        int count = Number();
        for (int i = 0; i < count; ++i)
        {
            entries.Add(read());
        }
        return entries;
    }

    /// <summary>Reads what a socket does.</summary>
    /// <returns>It.</returns>
    private SocketLine Line()
    {
        return new SocketLine(Flag(), Byte(), Flag(), Flag());
    }
}
