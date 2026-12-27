using System.Buffers.Binary;
using System.Text;

namespace DeadlockOPI.VpkTool.Binary;

public sealed record RawSource2Block(string TypeFourCc, uint TypeRaw, int DataOffset, byte[] Bytes);

public sealed record ParsedSource2Container(
    uint FileSize,
    ushort HeaderVersion,
    ushort ResourceVersion,
    List<RawSource2Block> Blocks,
    byte[] TrailingBytes);

/// <summary>
/// Surgical Source 2 compiled resource container reader and rebuilder.
/// Avoids Resource.Serialize() so untouched binary blocks (MVTX, MIDX, MDAT, CTRL, RED2, RERL, PHYS, INSG)
/// are always copied verbatim with identical SHA-256.
/// </summary>
public static class Source2ContainerRebuilder
{
    public const ushort KnownHeaderVersion = 12;

    public static ParsedSource2Container Parse(ReadOnlySpan<byte> raw)
    {
        if (raw.Length < 16)
        {
            throw new InvalidDataException($"Source 2 resource too small ({raw.Length} bytes).");
        }

        uint fileSize = BinaryPrimitives.ReadUInt32LittleEndian(raw[0..4]);
        ushort headerVersion = BinaryPrimitives.ReadUInt16LittleEndian(raw[4..6]);
        ushort resourceVersion = BinaryPrimitives.ReadUInt16LittleEndian(raw[6..8]);
        uint blockOffsetRel = BinaryPrimitives.ReadUInt32LittleEndian(raw[8..12]);
        uint blockCount = BinaryPrimitives.ReadUInt32LittleEndian(raw[12..16]);

        if (headerVersion != KnownHeaderVersion)
        {
            throw new InvalidDataException($"Unsupported Source 2 HeaderVersion={headerVersion} (expected {KnownHeaderVersion}).");
        }

        int tableStart = 8 + checked((int)blockOffsetRel);
        int tableEnd = checked(tableStart + (int)blockCount * 12);
        if (tableStart < 16 || tableEnd > raw.Length)
        {
            throw new InvalidDataException("Source 2 block directory exceeds buffer bounds.");
        }

        var blocks = new List<RawSource2Block>((int)blockCount);
        int maxEnd = tableEnd;
        for (int i = 0; i < blockCount; i++)
        {
            int entryPos = tableStart + i * 12;
            uint typeRaw = BinaryPrimitives.ReadUInt32LittleEndian(raw.Slice(entryPos, 4));
            string fourCc = Encoding.ASCII.GetString(raw.Slice(entryPos, 4));
            int relOffsetPos = entryPos + 4;
            int relOffset = BinaryPrimitives.ReadInt32LittleEndian(raw.Slice(relOffsetPos, 4));
            int blockSize = checked((int)BinaryPrimitives.ReadUInt32LittleEndian(raw.Slice(entryPos + 8, 4)));
            int absOffset = checked(relOffsetPos + relOffset);

            if (blockSize < 0 || absOffset < 0 || absOffset + blockSize > raw.Length)
            {
                throw new InvalidDataException($"Block '{fourCc}' out of bounds (offset={absOffset}, size={blockSize}, len={raw.Length}).");
            }

            byte[] data = raw.Slice(absOffset, blockSize).ToArray();
            blocks.Add(new RawSource2Block(fourCc, typeRaw, absOffset, data));
            if (absOffset + blockSize > maxEnd)
            {
                maxEnd = absOffset + blockSize;
            }
        }

        int trailingStart = (int)Math.Min(Math.Max(fileSize, (uint)maxEnd), (uint)raw.Length);
        byte[] trailing = trailingStart < raw.Length ? raw[trailingStart..].ToArray() : [];

        return new ParsedSource2Container(fileSize, headerVersion, resourceVersion, blocks, trailing);
    }

    public static byte[] Rebuild(
        ParsedSource2Container container,
        IReadOnlyDictionary<string, byte[]>? replacements = null,
        IReadOnlySet<string>? dropBlocks = null,
        byte[]? overrideTrailingBytes = null,
        bool placeDataLast = false)
    {
        var outputBlocks = new List<RawSource2Block>(container.Blocks.Count);
        RawSource2Block? deferredData = null;

        foreach (var block in container.Blocks)
        {
            if (dropBlocks != null && dropBlocks.Contains(block.TypeFourCc))
            {
                continue;
            }

            byte[] bytes = block.Bytes;
            if (replacements != null && replacements.TryGetValue(block.TypeFourCc, out var replaced))
            {
                bytes = replaced;
            }

            var entry = new RawSource2Block(block.TypeFourCc, block.TypeRaw, 0, bytes);
            if (placeDataLast && block.TypeFourCc == "DATA")
            {
                deferredData = entry;
            }
            else
            {
                outputBlocks.Add(entry);
            }
        }

        if (deferredData != null)
        {
            outputBlocks.Add(deferredData);
        }

        byte[] trailing = overrideTrailingBytes ?? container.TrailingBytes;

        int blockCount = outputBlocks.Count;
        int tableStart = 16;
        int cursor = tableStart + blockCount * 12;

        // Compute aligned block positions (16-byte alignment).
        var offsets = new int[blockCount];
        for (int i = 0; i < blockCount; i++)
        {
            cursor = AlignUp(cursor, 16);
            offsets[i] = cursor;
            cursor += outputBlocks[i].Bytes.Length;
        }

        // For .vtex_c trailing mip bytes, FileSize stops immediately after the final DATA block (no extra padding before pixel data).
        int fileSize = cursor;
        int totalLen = checked(fileSize + trailing.Length);
        byte[] result = new byte[totalLen];
        var span = result.AsSpan();

        BinaryPrimitives.WriteUInt32LittleEndian(span[0..4], (uint)fileSize);
        BinaryPrimitives.WriteUInt16LittleEndian(span[4..6], container.HeaderVersion);
        BinaryPrimitives.WriteUInt16LittleEndian(span[6..8], container.ResourceVersion);
        BinaryPrimitives.WriteUInt32LittleEndian(span[8..12], 8u); // table at offset 16 (8 + 8)
        BinaryPrimitives.WriteUInt32LittleEndian(span[12..16], (uint)blockCount);

        for (int i = 0; i < blockCount; i++)
        {
            int entryPos = tableStart + i * 12;
            int relOffsetPos = entryPos + 4;
            int absDataPos = offsets[i];

            BinaryPrimitives.WriteUInt32LittleEndian(span.Slice(entryPos, 4), outputBlocks[i].TypeRaw);
            BinaryPrimitives.WriteInt32LittleEndian(span.Slice(relOffsetPos, 4), absDataPos - relOffsetPos);
            BinaryPrimitives.WriteUInt32LittleEndian(span.Slice(entryPos + 8, 4), (uint)outputBlocks[i].Bytes.Length);

            outputBlocks[i].Bytes.CopyTo(span.Slice(absDataPos, outputBlocks[i].Bytes.Length));
        }

        if (trailing.Length > 0)
        {
            trailing.CopyTo(span.Slice(fileSize, trailing.Length));
        }

        return result;
    }

    public static bool TryGetBlock(ParsedSource2Container container, string fourCc, out RawSource2Block? block)
    {
        foreach (var b in container.Blocks)
        {
            if (b.TypeFourCc == fourCc)
            {
                block = b;
                return true;
            }
        }
        block = null;
        return false;
    }

    private static int AlignUp(int value, int alignment)
    {
        int rem = value % alignment;
        return rem == 0 ? value : value + (alignment - rem);
    }
}
