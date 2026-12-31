using System;
using System.Buffers.Binary;
using System.Net.Sockets;
using System.Threading.Tasks;

namespace DelsysApiBridge;

/// <summary>The connection to the C++ library: a socket file that only this user can open.</summary>
internal sealed class Connection : IDisposable
{
    /// <summary>The socket.</summary>
    private readonly Socket _socket = new(AddressFamily.Unix, SocketType.Stream, ProtocolType.Unspecified);

    /// <summary>Held while a message is sent, so that two threads do not mix theirs.</summary>
    private readonly object _sending = new();

    /// <summary>Connects.</summary>
    /// <param name="path">Name of the socket file, which the library has made.</param>
    public Connection(string path)
    {
        _socket.Connect(new UnixDomainSocketEndPoint(path));
    }

    /// <summary>Sends a message, whole, from any thread. When the library is gone it does nothing:
    /// Receive() says so.</summary>
    /// <param name="message">The message.</param>
    public void Send(MessageWriter message)
    {
        byte[] bytes = message.Finish();
        try
        {
            lock (_sending)
            {
                int sent = 0;
                while (sent < bytes.Length)
                {
                    sent += _socket.Send(bytes, sent, bytes.Length - sent, SocketFlags.None);
                }
            }
        }
        catch (Exception failure) when (failure is SocketException or ObjectDisposedException)
        {
        }
    }

    /// <summary>Waits for the next message.</summary>
    /// <returns>The message, or null when the library is gone.</returns>
    public async Task<MessageReader?> Receive()
    {
        byte[]? length = await Read(sizeof(int));
        if (length == null)
        {
            return null;
        }
        byte[]? message = await Read(BinaryPrimitives.ReadInt32LittleEndian(length));
        return message == null ? null : new MessageReader(message);
    }

    /// <summary>Ends the connection.</summary>
    public void Dispose()
    {
        _socket.Dispose();
    }

    /// <summary>Waits for some bytes.</summary>
    /// <param name="size">How many.</param>
    /// <returns>The bytes, or null when the library is gone.</returns>
    private async Task<byte[]?> Read(int size)
    {
        byte[] bytes = new byte[size];
        int read = 0;
        try
        {
            while (read < size)
            {
                int count = await _socket.ReceiveAsync(bytes.AsMemory(read), SocketFlags.None);
                if (count == 0)
                {
                    return null;
                }
                read += count;
            }
        }
        catch (Exception failure) when (failure is SocketException or ObjectDisposedException)
        {
            return null;
        }
        return bytes;
    }
}
