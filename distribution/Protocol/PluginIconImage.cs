using System.Buffers.Binary;

namespace DeskTools.Releases;

public static class PluginIconImage
{
    public const int MaxBytes = 256 * 1024;
    public const int MaxSide = 1024;
    public const int HeaderSize = 33;
    private static ReadOnlySpan<byte> PngHeader =>
        [137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, (byte)'I', (byte)'H', (byte)'D', (byte)'R'];

    public static bool IsSupportedPng(ReadOnlySpan<byte> bytes) =>
        bytes.Length is >= HeaderSize and <= MaxBytes &&
        bytes[..16].SequenceEqual(PngHeader) &&
        BinaryPrimitives.ReadUInt32BigEndian(bytes[16..]) is > 0 and <= MaxSide &&
        BinaryPrimitives.ReadUInt32BigEndian(bytes[20..]) is > 0 and <= MaxSide;
}
