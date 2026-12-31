using System;
using System.Globalization;
using System.IO;
using System.Threading.Tasks;

namespace DelsysApiBridge;

/// <summary>The bridge: it gives the C++ library of this repository what the library of Delsys says. It decides
/// nothing: which sensors, which modes, and what the values mean is decided in C++.</summary>
internal static class Program
{
    /// <summary>Longest time to free the base, when the C++ program has crashed: then nobody else ends this
    /// one.</summary>
    private static readonly TimeSpan LongestEnd = TimeSpan.FromSeconds(10);

    /// <summary>Connects to the C++ library, and does what it asks for, until it is gone.</summary>
    /// <param name="arguments">The name of the socket file.</param>
    /// <returns>0, or 2 when it was started by hand.</returns>
    private static async Task<int> Main(string[] arguments)
    {
        if (arguments.Length != 1)
        {
            Console.Error.WriteLine("delsys_api_bridge is started by delsys_api_client, not by hand.");
            return 2;
        }

        // Numbers have a point, whatever the language of this computer.
        CultureInfo.DefaultThreadCurrentCulture = CultureInfo.InvariantCulture;
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;

        // The library of Delsys could write the key there.
        Console.SetOut(TextWriter.Null);
        Console.SetError(TextWriter.Null);

        using Connection connection = new(arguments[0]);
        BaseStation station = new(connection);
        connection.Send(new MessageWriter(MessageKind.Hello)
            .Number(MessageWriter.ProtocolVersion)
            .Text(Environment.Version.ToString()));

        // One request after the other, but this loop never waits for them. So it sees that the C++ program is gone
        // also in the middle of a long search for sensors.
        Task request = Task.CompletedTask;
        while (await connection.Receive() is { } message)
        {
            if (message.Kind == MessageKind.CancelPair)
            {
                station.CancelPair();  // at once: the request that it ends still runs
                continue;
            }
            Task before = request;
            request = Task.Run(async () =>
            {
                await before;
                await Handle(station, connection, message);
            });
        }

        station.CancelPair();  // nobody waits for a sensor any more
        if (station.IsFound)
        {
            await Task.WhenAny(End(station, request), Task.Delay(LongestEnd));
        }
        Environment.Exit(0);  // the library of Delsys can have threads that never end
        return 0;
    }

    /// <summary>Waits for the request that still runs, and frees the base.</summary>
    /// <param name="station">The base.</param>
    /// <param name="request">The request.</param>
    private static async Task End(BaseStation station, Task request)
    {
        await request;
        await station.End();
    }

    /// <summary>Does what one message asks for, and answers it.</summary>
    /// <param name="station">The base.</param>
    /// <param name="connection">Gets the answer.</param>
    /// <param name="message">The message.</param>
    private static async Task Handle(BaseStation station, Connection connection, MessageReader message)
    {
        MessageWriter answer = new(MessageKind.Done);
        try
        {
            switch (message.Kind)
            {
                case MessageKind.Connect:
                    answer = await station.Connect(message.Text(), message.Text());
                    break;
                case MessageKind.Prepare:
                    answer = station.Prepare(message.Prepare());
                    break;
                case MessageKind.Pair:
                    answer = await station.Pair(message.Number(), message.Flag());
                    break;
                case MessageKind.Start:
                    station.Start();
                    break;
                case MessageKind.Stop:
                    await station.Stop();
                    break;
                default:
                    throw new InvalidOperationException("Message " + message.Kind + " is not known.");
            }
        }
        catch (Exception failure)
        {
            answer = station.Failed(failure);
        }
        connection.Send(answer);
    }
}
