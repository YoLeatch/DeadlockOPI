using System.Buffers.Binary;
using DeadlockOPI.VpkTool.Binary;
using DeadlockOPI.VpkTool.Models;
using ValveResourceFormat;
using ValveResourceFormat.ResourceTypes;

namespace DeadlockOPI.VpkTool.Patchers;

public sealed record VtexStripResult(
    bool Modified,
    byte[] Bytes,
    string Action,
    int OldWidth,
    int OldHeight,
    int NewWidth,
    int NewHeight,
    int OldMips,
    int NewMips,
    long EstimatedVramSavedBytes,
    long DiskBytesSaved,
    string Reason);

/// <summary>
/// Surgical zero-re-encode .vtex_c mip-stripper based on ValveResourceFormat Texture.cs layout.
/// Source 2 stores mips in trailing bytes from smallest (NumMipLevels - 1) to largest (0),
/// so dropping the K largest mips truncates the tail without decompressing LZ4/Zstd or re-encoding BCn.
/// </summary>
public static class VtexMipStripper
{
    private const int ExtraFallbackBits = 1;
    private const int ExtraSheet = 2;
    private const int ExtraMetadata = 3;
    private const int ExtraCompressedMipSize = 4;
    private const int ExtraCubemapRadianceSh = 5;

    private static readonly string[] AlwaysExcludedGlobs =
    [
        "panorama/**",
        "materials/ui/**",
        "materials/hud/**",
        "materials/minimap*",
        "materials/colorcorrection*",
        "*_lut*",
        "*_cubemap*",
        "*_envmap*",
        "*_font*",
        "materials/models/crosshair*"
    ];

    public static VtexStripResult Strip(string virtualPath, byte[] rawBytes, TexturesConfig config)
    {
        if (!config.Enabled)
        {
            return Skip(rawBytes, "textures_disabled");
        }

        string norm = PathGlobMatcher.Normalize(virtualPath);
        if (PathGlobMatcher.MatchesAny(norm, AlwaysExcludedGlobs) ||
            PathGlobMatcher.MatchesAny(norm, config.ExcludeGlobs))
        {
            return Skip(rawBytes, "excluded_glob");
        }

        // First inspect using VRF Texture so we rely on exact VRF format/flag classification.
        Texture tex;
        ushort version;
        VTexFlags flags;
        VTexFormat format;
        int width, height, depth, numMips;
        bool isRawAnyImage;
        bool isBlockCompressed;
        long[] uncompressedMipSizes;
        bool hasSheet;

        try
        {
            using var vrfRes = new Resource();
            using var ms = new MemoryStream(rawBytes, writable: false);
            vrfRes.Read(ms);
            if (vrfRes.DataBlock is not Texture t)
            {
                return Skip(rawBytes, "not_texture_resource");
            }
            tex = t;
            flags = t.Flags;
            format = t.Format;
            width = t.Width;
            height = t.Height;
            depth = t.Depth;
            numMips = t.NumMipLevels;
            isRawAnyImage = t.IsRawAnyImage;
            isBlockCompressed = IsBlockCompressedFormat(format);
            hasSheet = t.ExtraData.ContainsKey(VTexExtraData.SHEET);
            uncompressedMipSizes = new long[numMips];
            for (int m = 0; m < numMips; m++)
            {
                uncompressedMipSizes[m] = t.CalculateBufferSizeForMipLevel((uint)m);
            }
        }
        catch (Exception ex)
        {
            return Skip(rawBytes, $"vrf_parse_error:{ex.GetType().Name}");
        }

        // Parse raw container to inspect DATA header v1 + ExtraData offsets + trailing bytes.
        var container = Source2ContainerRebuilder.Parse(rawBytes);
        if (!Source2ContainerRebuilder.TryGetBlock(container, "DATA", out var dataBlock) || dataBlock == null)
        {
            return Skip(rawBytes, "missing_data_block");
        }
        if (dataBlock.Bytes.Length < 40)
        {
            return Skip(rawBytes, "data_block_too_small");
        }

        version = BinaryPrimitives.ReadUInt16LittleEndian(dataBlock.Bytes.AsSpan(0, 2));
        if (version != 1)
        {
            return Skip(rawBytes, $"unsupported_vtex_version_{version}");
        }
        if (isRawAnyImage)
        {
            return Skip(rawBytes, "raw_image_png_jpeg");
        }
        if (flags.HasFlag(VTexFlags.CUBE_TEXTURE) ||
            flags.HasFlag(VTexFlags.VOLUME_TEXTURE) ||
            flags.HasFlag(VTexFlags.TEXTURE_ARRAY) ||
            flags.HasFlag(VTexFlags.NO_LOD) ||
            flags.HasFlag(VTexFlags.PANORAMA_DILATE_COLOR) ||
            flags.HasFlag(VTexFlags.PANORAMA_CONVERT_TO_YCOCG_DXT5))
        {
            return Skip(rawBytes, $"excluded_flags_{flags}");
        }
        if (depth > 1 || (width <= 256 && height <= 256))
        {
            return Skip(rawBytes, "too_small_or_3d");
        }

        // Determine K and minimum dimension by semantic category.
        bool isHero = norm.Contains("materials/models/heroes/", StringComparison.OrdinalIgnoreCase);
        bool isNormal = format is VTexFormat.ATI2N ||
                        norm.Contains("_normal", StringComparison.OrdinalIgnoreCase) ||
                        norm.Contains("_nrm", StringComparison.OrdinalIgnoreCase);

        int k = config.WorldDropMips;
        int minDim = config.WorldMinDimension;
        if (isHero)
        {
            k = config.HeroDropMips;
            minDim = config.HeroMinDimension;
        }
        else if (isNormal)
        {
            k = config.NormalMapDropMips;
            minDim = config.NormalMapMinDimension;
        }
        if (hasSheet)
        {
            minDim = Math.Max(minDim, config.ParticleSheetMinDimension);
        }

        if (k <= 0)
        {
            return Skip(rawBytes, "drop_mips_zero");
        }
        if (numMips <= k)
        {
            return Skip(rawBytes, "insufficient_mips");
        }

        // Clamp K down if dropping K would violate minDim or BCn 4x4 block alignment.
        while (k > 0)
        {
            int nw = Math.Max(1, width >> k);
            int nh = Math.Max(1, height >> k);
            bool okMin = Math.Max(nw, nh) >= minDim;
            bool okBlock = !isBlockCompressed || (nw >= 4 && nh >= 4);
            if (okMin && okBlock)
            {
                break;
            }
            k--;
        }
        if (k <= 0)
        {
            return Skip(rawBytes, "min_dimension_guard");
        }

        // Walk raw ExtraData directory in DATA block.
        uint extraRelOffset = BinaryPrimitives.ReadUInt32LittleEndian(dataBlock.Bytes.AsSpan(0x20, 4));
        uint extraCount = BinaryPrimitives.ReadUInt32LittleEndian(dataBlock.Bytes.AsSpan(0x24, 4));
        int extraDirPos = 0x20 + checked((int)extraRelOffset);
        if (extraDirPos < 0 || extraDirPos + (int)extraCount * 12 > dataBlock.Bytes.Length)
        {
            return Skip(rawBytes, "invalid_extradata_dir");
        }

        int metadataAbs = -1;
        int compEntryAbs = -1;
        int compArrayAbs = -1;
        int compMipsCount = 0;
        int compMethod = 0;
        int[]? compressedMips = null;

        for (int i = 0; i < extraCount; i++)
        {
            int ep = extraDirPos + i * 12;
            uint etype = BinaryPrimitives.ReadUInt32LittleEndian(dataBlock.Bytes.AsSpan(ep, 4));
            int rel = BinaryPrimitives.ReadInt32LittleEndian(dataBlock.Bytes.AsSpan(ep + 4, 4));
            uint esize = BinaryPrimitives.ReadUInt32LittleEndian(dataBlock.Bytes.AsSpan(ep + 8, 4));
            int abs = checked(ep + 4 + rel);

            if (abs < 0 || abs + esize > dataBlock.Bytes.Length)
            {
                return Skip(rawBytes, "extradata_oob");
            }

            if (etype == ExtraCubemapRadianceSh)
            {
                return Skip(rawBytes, "cubemap_radiance_sh");
            }
            if (etype == ExtraFallbackBits)
            {
                // Intentionally preserved verbatim; validated in-game in EXP-M03.
            }
            else if (etype == ExtraSheet)
            {
                // Normalized UVs stay valid across mip reductions.
            }
            else if (etype == ExtraMetadata && esize >= 6)
            {
                metadataAbs = abs;
            }
            else if (etype == ExtraCompressedMipSize && esize >= 12)
            {
                compEntryAbs = abs;
                compMethod = BinaryPrimitives.ReadInt32LittleEndian(dataBlock.Bytes.AsSpan(abs, 4));
                int mipsOffsetField = abs + 4;
                int mipsRel = BinaryPrimitives.ReadInt32LittleEndian(dataBlock.Bytes.AsSpan(mipsOffsetField, 4));
                compMipsCount = BinaryPrimitives.ReadInt32LittleEndian(dataBlock.Bytes.AsSpan(abs + 8, 4));
                compArrayAbs = checked(mipsOffsetField + mipsRel);

                if (compMipsCount != numMips || compArrayAbs < 0 || compArrayAbs + compMipsCount * 4 > dataBlock.Bytes.Length)
                {
                    return Skip(rawBytes, "invalid_compressed_mip_table");
                }
                if (compArrayAbs + compMipsCount * 4 != dataBlock.Bytes.Length)
                {
                    // Ensure slicing trailing int32 entries does not shift subsequent sub-blocks.
                    return Skip(rawBytes, "compressed_mip_table_not_at_data_end");
                }
                if (compMethod is not (0 or 1 or 2))
                {
                    return Skip(rawBytes, $"unsupported_mip_compression_{compMethod}");
                }

                compressedMips = new int[compMipsCount];
                for (int m = 0; m < compMipsCount; m++)
                {
                    compressedMips[m] = BinaryPrimitives.ReadInt32LittleEndian(dataBlock.Bytes.AsSpan(compArrayAbs + m * 4, 4));
                }
            }
        }

        // Compute exact trailing bytes to keep (mips K .. numMips - 1, stored smallest -> largest!).
        long bytesToKeep = 0;
        long totalExpectedDisk = 0;
        long vramBefore = 0;
        long vramAfter = 0;
        for (int m = 0; m < numMips; m++)
        {
            long uncomp = uncompressedMipSizes[m];
            vramBefore += uncomp;
            // Trap from Texture.cs#L1164-L1194: if CompressedMips[m] >= uncomp, that mip is stored raw!
            long onDisk = (compressedMips != null && compMethod != 0)
                ? Math.Min(uncomp, compressedMips[m])
                : uncomp;
            totalExpectedDisk += onDisk;
            if (m >= k)
            {
                bytesToKeep += onDisk;
                vramAfter += uncomp;
            }
        }

        if (container.TrailingBytes.Length < totalExpectedDisk)
        {
            return Skip(rawBytes, $"trailing_data_short_{container.TrailingBytes.Length}_lt_{totalExpectedDisk}");
        }
        if (bytesToKeep <= 0 || bytesToKeep > container.TrailingBytes.Length)
        {
            return Skip(rawBytes, "invalid_bytes_to_keep");
        }

        int newWidth = Math.Max(1, width >> k);
        int newHeight = Math.Max(1, height >> k);
        int newMips = numMips - k;

        // Build mutated DATA block.
        int newDataLen = compressedMips != null ? dataBlock.Bytes.Length - (k * 4) : dataBlock.Bytes.Length;
        byte[] newData = new byte[newDataLen];
        dataBlock.Bytes.AsSpan(0, newDataLen).CopyTo(newData);

        BinaryPrimitives.WriteUInt16LittleEndian(newData.AsSpan(0x14, 2), (ushort)newWidth);
        BinaryPrimitives.WriteUInt16LittleEndian(newData.AsSpan(0x16, 2), (ushort)newHeight);
        newData[0x1B] = (byte)newMips;

        if (metadataAbs >= 0)
        {
            ushort drw = BinaryPrimitives.ReadUInt16LittleEndian(newData.AsSpan(metadataAbs + 2, 2));
            ushort drh = BinaryPrimitives.ReadUInt16LittleEndian(newData.AsSpan(metadataAbs + 4, 2));
            if (drw > 0) BinaryPrimitives.WriteUInt16LittleEndian(newData.AsSpan(metadataAbs + 2, 2), (ushort)Math.Max(1, drw >> k));
            if (drh > 0) BinaryPrimitives.WriteUInt16LittleEndian(newData.AsSpan(metadataAbs + 4, 2), (ushort)Math.Max(1, drh >> k));
        }

        if (compressedMips != null && compEntryAbs >= 0 && compArrayAbs >= 0)
        {
            BinaryPrimitives.WriteInt32LittleEndian(newData.AsSpan(compEntryAbs + 8, 4), newMips);
            for (int m = 0; m < newMips; m++)
            {
                BinaryPrimitives.WriteInt32LittleEndian(newData.AsSpan(compArrayAbs + m * 4, 4), compressedMips[m + k]);
            }
        }

        // Copy strictly the smallest mips (first bytesToKeep bytes of trailingBytes) verbatim.
        byte[] newTrailing = container.TrailingBytes.AsSpan(0, checked((int)bytesToKeep)).ToArray();

        var replacements = new Dictionary<string, byte[]>(StringComparer.Ordinal)
        {
            ["DATA"] = newData
        };
        byte[] rebuilt = Source2ContainerRebuilder.Rebuild(
            container,
            replacements: replacements,
            overrideTrailingBytes: newTrailing,
            placeDataLast: true);

        // Fail-closed validation: re-open in VRF and verify dimensions/mip count/size match.
        try
        {
            using var checkRes = new Resource();
            using var checkMs = new MemoryStream(rebuilt, writable: false);
            checkRes.Read(checkMs);
            if (checkRes.DataBlock is not Texture checkTex ||
                checkTex.Width != newWidth ||
                checkTex.Height != newHeight ||
                checkTex.NumMipLevels != newMips)
            {
                return Skip(rawBytes, "post_rebuild_vrf_mismatch");
            }
            if (checkTex.CalculateTextureDataSize() != newTrailing.Length && compMethod == 0)
            {
                return Skip(rawBytes, "post_rebuild_datasize_mismatch");
            }
        }
        catch (Exception ex)
        {
            return Skip(rawBytes, $"post_rebuild_vrf_error:{ex.GetType().Name}");
        }

        return new VtexStripResult(
            Modified: true,
            Bytes: rebuilt,
            Action: $"mip_strip_k{k}",
            OldWidth: width,
            OldHeight: height,
            NewWidth: newWidth,
            NewHeight: newHeight,
            OldMips: numMips,
            NewMips: newMips,
            EstimatedVramSavedBytes: vramBefore - vramAfter,
            DiskBytesSaved: rawBytes.Length - rebuilt.Length,
            Reason: "ok");
    }

    private static bool IsBlockCompressedFormat(VTexFormat fmt)
    {
        return fmt is VTexFormat.DXT1 or VTexFormat.DXT5 or VTexFormat.BC6H or VTexFormat.BC7 or
            VTexFormat.ATI1N or VTexFormat.ATI2N or VTexFormat.ETC2 or VTexFormat.ETC2_EAC;
    }

    private static VtexStripResult Skip(byte[] raw, string reason) =>
        new(false, raw, "skip", 0, 0, 0, 0, 0, 0, 0, 0, reason);
}
