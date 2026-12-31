using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace DelsysApiBridge;

/// <summary>The key and the licence of Delsys. They are only here: no message, no command line and
/// no log ever has a piece of them.</summary>
internal sealed class Credentials
{
    /// <summary>A shorter piece is not hidden: it could be any word.</summary>
    private const int ShortestPiece = 8;

    /// <summary>What Hide() takes out, the longest first.</summary>
    private readonly List<string> _pieces;

    /// <summary>Reads the two files.</summary>
    /// <param name="keyFile">Name of the file with the key.</param>
    /// <param name="licenseFile">Name of the file with the licence.</param>
    public Credentials(string keyFile, string licenseFile)
    {
        // ReadAllText takes the mark away that Windows writes in front of a text.
        Key = File.ReadAllText(keyFile).Trim();
        License = File.ReadAllText(licenseFile).Trim();
        if (Key.Length == 0 || License.Length == 0)
        {
            throw new InvalidDataException("One of the two files is empty.");
        }
        char[] ends = { ' ', '\t', '\r', '\n', '<', '>', '"', '=' };
        _pieces = (Key + "\n" + License)
            .Split(ends, StringSplitOptions.RemoveEmptyEntries)
            .Where(piece => piece.Length >= ShortestPiece)
            .OrderByDescending(piece => piece.Length)
            .ToList();
        _pieces.InsertRange(0, new[] { License, Key });
    }

    /// <summary>The key.</summary>
    public string Key { get; }

    /// <summary>The licence.</summary>
    public string License { get; }

    /// <summary>Takes every piece of the key and of the licence out of a text.</summary>
    /// <param name="text">A text that the library of Delsys has written, as an error.</param>
    /// <returns>The text without them.</returns>
    public string Hide(string text)
    {
        return _pieces.Aggregate(text, (hidden, piece) => hidden.Replace(piece, "(hidden)"));
    }
}
