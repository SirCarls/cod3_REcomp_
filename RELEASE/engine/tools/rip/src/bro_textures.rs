//! Big Red One (original Xbox) textures for the HD pack, keyed the way the
//! port's texture loader finds them (`bro/src/ngl/ngl_texture_load.c`).
//!
//! Big Red One's textures are ordinary DDS files: a 128-byte header, then
//! the levels row by row (not swizzled). The loader keys a texture on the
//! name the game gives it (a 32-byte NGL name: a 4-byte hash, then up to 28
//! bytes of lower-case name) and the pack is looked up by:
//!
//! - `namekey`, FNV-1a 64 of that lower-case name (up to its first NUL);
//! - `filekey`, FNV-1a 64 of the whole DDS file as read, header included.
//!
//! A picture is `<namekey>_<filekey>.png` (16 lowercase hex digits each).
//! The port tries that name first, then `<namekey>.png`; this writes only
//! the first, which can't give a texture another file's picture (every
//! mission's loading map is loaded under the one name `texload`).
//!
//! The DDS files come from two places:
//!
//! - the disc (its copy in the game's folder). Most textures are packed in
//!   the level archives, `.cod` files whose first bytes are `KAPF` (see
//!   `archive_entries`); each entry is a whole DDS file under the name the
//!   game gives the texture, so both keys are exact. A few are loose `.dds`
//!   files (`textures\`, `bonus\`): a loose file's name is a best guess,
//!   its stem in lower case cut to 28 bytes, and its filekey is exact.
//! - the port's texture dump (`BRO_TEX_DUMP_DIR`, `--dump`), which saves
//!   each texture it loads as `<name>__<filekey>.dds`, so both keys are
//!   exact. It adds the few textures that aren't in the disc's files as
//!   they are (the start-up font and spinner, the loading map).
//!
//! Checked 2026-11-25 against the port's own log (BRO_HD_TEXTURES_LOG, one
//! level played): 365 of its 371 textures are archive entries with both
//! keys equal, and the 6 others are the start-up ones above.

use crate::hd::KEYS_FILE;
use crate::output::write_if_changed;
use std::collections::BTreeMap;
use std::ops::Range;
use std::path::{Path, PathBuf};

/// The longest name an NGL name holds (32 bytes less its 4-byte hash).
const NAME_BYTES: usize = 28;
/// Where the DDS header's fields are, counted from the file's start (after
/// the 4-byte "DDS " magic).
const HEADER_BYTES: usize = 128;
const HEIGHT_AT: usize = 12;
const WIDTH_AT: usize = 16;
const PIXEL_FLAGS_AT: usize = 80;
const FOURCC_AT: usize = 84;
const BIT_COUNT_AT: usize = 88;
const MASKS_AT: usize = 92; // red, green, blue, alpha
const CAPS2_AT: usize = 112;
/// DDS pixel format flags and caps.
const DDPF_ALPHAPIXELS: u32 = 0x1;
const DDPF_ALPHA: u32 = 0x2;
const DDPF_FOURCC: u32 = 0x4;
const DDPF_PALETTEINDEXED8: u32 = 0x20;
const DDPF_LUMINANCE: u32 = 0x2_0000;
const DDSCAPS2_CUBEMAP: u32 = 0x200;
/// The level archives (KAPF): their magic, and the sizes of a group, a
/// section and an entry record. Every field is a little-endian u32 offset
/// or size from the archive's start unless said otherwise.
const ARCHIVE_MAGIC: &[u8; 4] = b"KAPF";
const GROUPS_AT: usize = 0x8; // the group array's offset, then its count (+0xC)
const GROUP_BYTES: usize = 0x18; // +0xC u16 sections, +0xE u16 entries, +0x10 and +0x14 their arrays
const SECTION_BYTES: usize = 0x1C; // +0 where its bytes are in the archive
const ENTRY_BYTES: usize = 0x14; // +0 name, +8 size, +0xC section, +0x10 offset in the section

type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;

/// FNV-1a 64, the hash the port's loader uses for names and file bytes.
pub fn fnv1a64(bytes: &[u8]) -> u64 {
    bytes.iter().fold(0xCBF2_9CE4_8422_2325, |hash, &b| {
        (hash ^ u64::from(b)).wrapping_mul(0x0000_0100_0000_01B3)
    })
}

fn u32_at(d: &[u8], at: usize) -> Option<u32> {
    d.get(at..at + 4)
        .map(|b| u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
}

fn u16_at(d: &[u8], at: usize) -> Option<u16> {
    d.get(at..at + 2).map(|b| u16::from_le_bytes([b[0], b[1]]))
}

/// The entries of a level archive (`.cod`, KAPF): each one's name and where
/// its bytes are. None when the archive isn't one or an entry points
/// outside it (a cut-off copy).
pub fn archive_entries(data: &[u8]) -> Option<Vec<(String, Range<usize>)>> {
    if !data.starts_with(ARCHIVE_MAGIC) {
        return None;
    }
    let at = |offset: usize| u32_at(data, offset).map(|v| v as usize);
    let (groups, group_count) = (at(GROUPS_AT)?, at(GROUPS_AT + 4)?);
    let mut entries = Vec::new();
    for g in 0..group_count {
        let group = groups.checked_add(g.checked_mul(GROUP_BYTES)?)?;
        let sections = usize::from(u16_at(data, group + 0xC)?);
        let count = usize::from(u16_at(data, group + 0xE)?);
        let (section_array, entry_array) = (at(group + 0x10)?, at(group + 0x14)?);
        for e in 0..count {
            let entry = entry_array + e * ENTRY_BYTES;
            let (name_at, size) = (at(entry)?, at(entry + 0x8)?);
            let (section, offset) = (at(entry + 0xC)?, at(entry + 0x10)?);
            if section >= sections {
                return None;
            }
            let start = at(section_array + section * SECTION_BYTES)?.checked_add(offset)?;
            let end = start.checked_add(size)?;
            let name = data.get(name_at..)?;
            let name = &name[..name.iter().position(|&b| b == 0)?];
            if end > data.len() {
                return None;
            }
            entries.push((String::from_utf8_lossy(name).into_owned(), start..end));
        }
    }
    Some(entries)
}

/// Why a file was not listed.
#[derive(Debug, PartialEq, Eq, PartialOrd, Ord, Clone, Copy)]
pub enum Skip {
    /// Not a DDS file, or shorter than its header says.
    NotDds,
    /// A level archive that isn't one, or is cut off.
    Archive,
    /// A cube map: the port doesn't decode those yet.
    Cube,
    /// A pixel format this doesn't decode (P8 DDS files).
    Format,
}

/// Level 0 of a DDS file as RGBA8, with its size and a short format label.
pub fn decode_dds(file: &[u8]) -> std::result::Result<(u32, u32, &'static str, Vec<u8>), Skip> {
    if !file.starts_with(b"DDS ") || file.len() < HEADER_BYTES {
        return Err(Skip::NotDds);
    }
    let field = |at| u32_at(file, at).ok_or(Skip::NotDds);
    let (height, width) = (field(HEIGHT_AT)?, field(WIDTH_AT)?);
    if width == 0 || height == 0 || width > 8192 || height > 8192 {
        return Err(Skip::NotDds);
    }
    if field(CAPS2_AT)? & DDSCAPS2_CUBEMAP != 0 {
        return Err(Skip::Cube);
    }
    let flags = field(PIXEL_FLAGS_AT)?;
    let data = &file[HEADER_BYTES..];
    let (w, h) = (width as usize, height as usize);
    if flags & DDPF_FOURCC != 0 {
        let (format, label) = match &file[FOURCC_AT..FOURCC_AT + 4] {
            b"DXT1" => (xenos::bc::BlockFormat::Bc1, "DXT1"),
            b"DXT2" | b"DXT3" => (xenos::bc::BlockFormat::Bc2, "DXT3"),
            b"DXT4" | b"DXT5" => (xenos::bc::BlockFormat::Bc3, "DXT5"),
            _ => return Err(Skip::Format),
        };
        let rgba = xenos::bc::decode(format, w, h, data).ok_or(Skip::NotDds)?;
        return Ok((width, height, label, rgba));
    }
    if flags & DDPF_PALETTEINDEXED8 != 0 {
        return Err(Skip::Format);
    }
    let bits = field(BIT_COUNT_AT)? as usize;
    if !matches!(bits, 8 | 16 | 24 | 32) {
        return Err(Skip::Format);
    }
    let masks = [
        field(MASKS_AT)?,
        field(MASKS_AT + 4)?,
        field(MASKS_AT + 8)?,
        field(MASKS_AT + 12)?,
    ];
    let has_alpha = flags & (DDPF_ALPHAPIXELS | DDPF_ALPHA) != 0 && masks[3] != 0;
    let bytes = bits / 8;
    if data.len() < w * h * bytes {
        return Err(Skip::NotDds);
    }
    let label = match (flags & DDPF_LUMINANCE != 0, flags & DDPF_ALPHA != 0, bits) {
        (true, _, 8) if has_alpha => "A4L4",
        (true, _, _) => "L8",
        (_, true, _) => "A8",
        (_, _, 32) if has_alpha => "A8R8G8B8",
        (_, _, 32) => "X8R8G8B8",
        (_, _, 16) if masks[3] == 0x8000 => "A1R5G5B5",
        (_, _, 16) if masks[3] == 0xF000 => "A4R4G4B4",
        (_, _, 16) => "R5G6B5",
        _ => "RGB",
    };
    let mut rgba = vec![0u8; w * h * 4];
    for (texel, out) in data.chunks_exact(bytes).zip(rgba.chunks_exact_mut(4)) {
        let mut word = [0u8; 4];
        word[..bytes].copy_from_slice(texel);
        let value = u32::from_le_bytes(word);
        let channel = |mask: u32| -> u8 {
            if mask == 0 {
                return 0;
            }
            let max = mask >> mask.trailing_zeros();
            (((value & mask) >> mask.trailing_zeros()) * 255 / max) as u8
        };
        let (r, g, b) = if flags & DDPF_LUMINANCE != 0 {
            let l = channel(masks[0]);
            (l, l, l)
        } else if flags & DDPF_ALPHA != 0 {
            (255, 255, 255) // an alpha-only texture: white, shaped by its alpha
        } else {
            (channel(masks[0]), channel(masks[1]), channel(masks[2]))
        };
        let a = if has_alpha { channel(masks[3]) } else { 255 };
        out.copy_from_slice(&[r, g, b, a]);
    }
    Ok((width, height, label, rgba))
}

/// The texture's NGL name and whether it is certain: a dumped
/// `<name>__<filekey>.dds` names it (when the filekey is this file's), a
/// loose file is guessed from its stem.
pub fn texture_name(stem: &str, filekey: u64) -> (String, bool) {
    if let Some((name, key)) = stem.rsplit_once("__") {
        if u64::from_str_radix(key, 16) == Ok(filekey) && key.len() == 16 {
            return (name.to_string(), true);
        }
    }
    (ngl_name(stem), false)
}

/// A file name's stem as the game names the texture: lower case, cut to
/// the 28 bytes an NGL name holds.
pub fn ngl_name(stem: &str) -> String {
    let mut name = stem.to_lowercase();
    while name.len() > NAME_BYTES {
        name.pop();
    }
    name
}

/// The file name of a picture in the pack (without `.png`).
pub fn picture_name(namekey: u64, filekey: u64) -> String {
    format!("{namekey:016x}_{filekey:016x}")
}

/// Where a texture's name comes from.
#[derive(Clone, Copy)]
enum NameFrom {
    /// A level archive's entry name.
    Archive,
    /// A loose file's: the dump's `<name>__<filekey>`, or else its stem (a
    /// guess).
    File,
}

/// What one job reads: a level archive or a loose DDS file, and the folder
/// it was found under (for the source column).
struct Input<'a> {
    file: PathBuf,
    root: &'a Path,
    archive: bool,
}

/// `rip bro-hd-textures <folder> <out_dir> [--dump <folder>]`: every
/// texture in the folder's level archives and loose DDS files (the disc's
/// files, or the port's dump by itself) and in the dump folder, as
/// `<out_dir>/textures/<namekey>_<filekey>.png`, once each, with
/// `hd_keys.tsv` in the columns the setup tool's upscaler reads (namekey,
/// width, height, format, name, file, kind) and three more: filekey, where
/// the name comes from (`dump`, `archive`, or `stem` for a guess) and the
/// file (`<archive>:<entry>` for an archive's).
pub fn hd_textures(
    input: &Path,
    out_dir: &Path,
    dump: Option<&Path>,
    workers: usize,
) -> Result<bool> {
    // Archives first: they are the slow jobs.
    let mut inputs = Vec::new();
    for (root, archives) in [(input, true), (input, false)]
        .into_iter()
        .chain(dump.map(|d| (d, false)))
    {
        let extension = if archives { "cod" } else { "dds" };
        for file in crate::jobs::find_files(root, extension)? {
            inputs.push(Input {
                file,
                root,
                archive: archives,
            });
        }
    }
    if inputs.is_empty() {
        return Err(format!("no .cod or .dds files under {}", input.display()).into());
    }
    let textures = out_dir.join("textures");
    std::fs::create_dir_all(&textures)?;
    // Per picture: its first fields (written by the job that claimed it),
    // and the first place it was found in input order, so the list is the
    // same however the jobs ran (the levels share many textures).
    let heads = std::sync::Mutex::new(BTreeMap::<String, String>::new());
    let sources = std::sync::Mutex::new(BTreeMap::<String, ((usize, usize), String)>::new());
    let claims = crate::jobs::Claims::default();
    let texture = |bytes: &[u8],
                   stem: &str,
                   from: NameFrom,
                   order: (usize, usize),
                   shown: String|
     -> std::io::Result<std::result::Result<(), Skip>> {
        let filekey = fnv1a64(bytes);
        let (name, from) = match from {
            NameFrom::Archive => (ngl_name(stem), "archive"),
            _ => match texture_name(stem, filekey) {
                (name, true) => (name, "dump"),
                (name, false) => (name, "stem"),
            },
        };
        let namekey = fnv1a64(name.as_bytes());
        let picture = picture_name(namekey, filekey);
        sources
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .entry(picture.clone())
            .and_modify(|first| {
                if order < first.0 {
                    *first = (order, format!("{from}\t{shown}"));
                }
            })
            .or_insert_with(|| (order, format!("{from}\t{shown}")));
        if !claims.claim(&picture) {
            return Ok(Ok(()));
        }
        let (width, height, label, rgba) = match decode_dds(bytes) {
            Ok(level) => level,
            Err(skip) => return Ok(Err(skip)),
        };
        let png = png_write::encode_rgba(width, height, &rgba);
        write_if_changed(&textures.join(format!("{picture}.png")), &png)?;
        let head = format!(
            "{namekey:016x}\t{width}\t{height}\t{label}\t{name}\t{picture}\tdiffuse\t{filekey:016x}"
        );
        heads
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .insert(picture, head);
        Ok(Ok(()))
    };
    let mut skipped = BTreeMap::<Skip, usize>::new();
    let mut failures = 0;
    let inputs: Vec<(usize, Input)> = inputs.into_iter().enumerate().collect();
    crate::jobs::for_each_parallel(
        &inputs,
        workers,
        |(index, input)| -> std::io::Result<Vec<Skip>> {
            let bytes = std::fs::read(&input.file)?;
            let shown = input
                .file
                .strip_prefix(input.root)
                .unwrap_or(&input.file)
                .display()
                .to_string()
                .replace('\\', "/");
            let mut skips = Vec::new();
            if !input.archive {
                let stem = input.file.file_stem().unwrap_or_default().to_string_lossy();
                if let Err(skip) = texture(&bytes, &stem, NameFrom::File, (*index, 0), shown)? {
                    skips.push(skip);
                }
                return Ok(skips);
            }
            let Some(entries) = archive_entries(&bytes) else {
                return Ok(vec![Skip::Archive]);
            };
            // Only DDS entries are textures the port replaces (.ddsmp and
            // .ifl entries, which the game also loads as textures, are not
            // in the log's list yet).
            for (number, (entry, range)) in entries.into_iter().enumerate() {
                let path = Path::new(&entry);
                if !path
                    .extension()
                    .is_some_and(|e| e.eq_ignore_ascii_case("dds"))
                {
                    continue;
                }
                let stem = path.file_stem().unwrap_or_default().to_string_lossy();
                if let Err(skip) = texture(
                    &bytes[range],
                    &stem,
                    NameFrom::Archive,
                    (*index, number),
                    format!("{shown}:{entry}"),
                )? {
                    skips.push(skip);
                }
            }
            Ok(skips)
        },
        |(_, input), result| match result {
            Ok(skips) => skips
                .into_iter()
                .for_each(|skip| *skipped.entry(skip).or_default() += 1),
            Err(e) => {
                failures += 1;
                eprintln!("error: {}: {e}", input.file.display());
            }
        },
    );
    let heads = heads.into_inner().unwrap_or_else(|e| e.into_inner());
    let sources = sources.into_inner().unwrap_or_else(|e| e.into_inner());
    let mut text = String::from(
        "# namekey\twidth\theight\tformat\tname\tfile\tkind\tfilekey\tname_from\tsource\n",
    );
    for (picture, head) in &heads {
        let source = sources.get(picture).map_or("", |(_, s)| s.as_str());
        text.push_str(&format!("{head}\t{source}\n"));
    }
    write_if_changed(&textures.join(KEYS_FILE), text.as_bytes())?;
    println!(
        "{KEYS_FILE}: {} pictures for the HD pack from {} files; not listed: {skipped:?}",
        heads.len(),
        inputs.len()
    );
    Ok(failures == 0)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// A DDS file with the given pixel format fields and data.
    fn dds(
        width: u32,
        height: u32,
        flags: u32,
        fourcc: &[u8; 4],
        bits: u32,
        masks: [u32; 4],
        data: &[u8],
    ) -> Vec<u8> {
        let mut f = vec![0u8; HEADER_BYTES];
        f[..4].copy_from_slice(b"DDS ");
        f[HEIGHT_AT..HEIGHT_AT + 4].copy_from_slice(&height.to_le_bytes());
        f[WIDTH_AT..WIDTH_AT + 4].copy_from_slice(&width.to_le_bytes());
        f[PIXEL_FLAGS_AT..PIXEL_FLAGS_AT + 4].copy_from_slice(&flags.to_le_bytes());
        f[FOURCC_AT..FOURCC_AT + 4].copy_from_slice(fourcc);
        f[BIT_COUNT_AT..BIT_COUNT_AT + 4].copy_from_slice(&bits.to_le_bytes());
        for (i, m) in masks.iter().enumerate() {
            f[MASKS_AT + 4 * i..MASKS_AT + 4 * i + 4].copy_from_slice(&m.to_le_bytes());
        }
        f.extend(data);
        f
    }

    #[test]
    fn a8r8g8b8_and_r5g6b5_decode_to_rgba() {
        let argb = [0x00FF_0000, 0x0000_FF00, 0x0000_00FF, 0xFF00_0000];
        let f = dds(
            1,
            1,
            DDPF_ALPHAPIXELS,
            b"\0\0\0\0",
            32,
            argb,
            &[3, 2, 1, 0x80],
        );
        assert_eq!(
            decode_dds(&f).unwrap(),
            (1, 1, "A8R8G8B8", vec![1, 2, 3, 0x80])
        );
        let f = dds(
            1,
            1,
            0,
            b"\0\0\0\0",
            16,
            [0xF800, 0x07E0, 0x001F, 0],
            &0xF800u16.to_le_bytes(),
        );
        assert_eq!(decode_dds(&f).unwrap().3, [255, 0, 0, 255]);
    }

    #[test]
    fn luminance_and_alpha_only_textures() {
        let f = dds(
            1,
            1,
            DDPF_LUMINANCE | DDPF_ALPHAPIXELS,
            b"\0\0\0\0",
            8,
            [0x0F, 0, 0, 0xF0],
            &[0x3F],
        );
        assert_eq!(
            decode_dds(&f).unwrap(),
            (1, 1, "A4L4", vec![255, 255, 255, 0x33])
        );
        let f = dds(1, 1, DDPF_ALPHA, b"\0\0\0\0", 8, [0, 0, 0, 0xFF], &[7]);
        assert_eq!(decode_dds(&f).unwrap().3, [255, 255, 255, 7]);
    }

    #[test]
    fn cube_maps_and_palettes_are_skipped() {
        let mut f = dds(4, 4, DDPF_FOURCC, b"DXT1", 0, [0; 4], &[0; 8]);
        assert_eq!(decode_dds(&f).unwrap().2, "DXT1");
        f[CAPS2_AT..CAPS2_AT + 4].copy_from_slice(&DDSCAPS2_CUBEMAP.to_le_bytes());
        assert_eq!(decode_dds(&f).unwrap_err(), Skip::Cube);
        let f = dds(1, 1, DDPF_PALETTEINDEXED8, b"\0\0\0\0", 8, [0; 4], &[0]);
        assert_eq!(decode_dds(&f).unwrap_err(), Skip::Format);
    }

    #[test]
    fn a_dumped_file_names_itself_and_a_loose_one_is_guessed() {
        let key = 0x0123_4567_89ab_cdefu64;
        assert_eq!(
            texture_name("texload__0123456789abcdef", key),
            ("texload".into(), true)
        );
        // Another file's key: the whole stem is the guess.
        assert!(!texture_name("texload__0123456789abcdee", key).1);
        let (name, certain) = texture_name("Sicily", key);
        assert_eq!((name.as_str(), certain), ("sicily", false));
        assert_eq!(texture_name(&"x".repeat(40), key).0.len(), NAME_BYTES);
        assert_eq!(picture_name(1, 2), "0000000000000001_0000000000000002");
    }

    /// A KAPF archive with one group, one section and the given entries.
    fn archive(files: &[(&str, &[u8])]) -> Vec<u8> {
        let groups = 0x20;
        let sections = groups + GROUP_BYTES;
        let entries = sections + SECTION_BYTES;
        let names = entries + files.len() * ENTRY_BYTES;
        let mut name_bytes = Vec::new();
        let mut name_at = Vec::new();
        for (name, _) in files {
            name_at.push(names + name_bytes.len());
            name_bytes.extend(name.as_bytes());
            name_bytes.push(0);
        }
        let data = names + name_bytes.len();
        let mut a = vec![0u8; data];
        let put = |a: &mut Vec<u8>, at: usize, v: usize| {
            a[at..at + 4].copy_from_slice(&(v as u32).to_le_bytes())
        };
        a[..4].copy_from_slice(ARCHIVE_MAGIC);
        put(&mut a, GROUPS_AT, groups);
        put(&mut a, GROUPS_AT + 4, 1);
        a[groups + 0xC..groups + 0xE].copy_from_slice(&1u16.to_le_bytes());
        a[groups + 0xE..groups + 0x10].copy_from_slice(&(files.len() as u16).to_le_bytes());
        put(&mut a, groups + 0x10, sections);
        put(&mut a, groups + 0x14, entries);
        put(&mut a, sections, data);
        let mut offset = 0;
        for (i, (_, bytes)) in files.iter().enumerate() {
            let entry = entries + i * ENTRY_BYTES;
            put(&mut a, entry, name_at[i]);
            put(&mut a, entry + 0x8, bytes.len());
            put(&mut a, entry + 0x10, offset);
            offset += bytes.len();
        }
        a[names..data].copy_from_slice(&name_bytes);
        files.iter().for_each(|(_, bytes)| a.extend(*bytes));
        a
    }

    #[test]
    fn a_level_archives_entries_are_found() {
        let a = archive(&[
            ("1_tank_us.dds", &b"DDS one"[..]),
            ("tank.xbmesh", &b"mesh"[..]),
        ]);
        let entries = archive_entries(&a).unwrap();
        assert_eq!(entries.len(), 2);
        assert_eq!(entries[0].0, "1_tank_us.dds");
        assert_eq!(&a[entries[0].1.clone()], b"DDS one");
        assert_eq!(&a[entries[1].1.clone()], b"mesh");
        // Cut off: an entry past the end is refused, as is another file.
        assert!(archive_entries(&a[..a.len() - 1]).is_none());
        assert!(archive_entries(b"Spark Pack").is_none());
        assert_eq!(ngl_name("Single_Front_menu"), "single_front_menu");
    }
}
