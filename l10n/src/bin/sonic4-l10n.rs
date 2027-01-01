//! Developer tool: builds overlays and writes PNG previews and the coverage matrix.
//!
//!   sonic4-l10n build   <data.cpk> <lang> <out.s4lp> [<path in the archive>=<file>...]
//!   sonic4-l10n mods    <data.cpk> <lang> <folder for the result> <mod folder>...
//!   sonic4-l10n mod-new   <folder> [name]          a new mod with an example
//!   sonic4-l10n mod-check <folder> [data.cpk]       what is wrong with it; with the game, also its files
//!   sonic4-l10n mod-pack  <folder> <out.zip>
//!   sonic4-l10n extract   <data.cpk> <folder> [part of a path]   files of the game, laid out as in a mod
//!   sonic4-l10n phone   <resources.dz or .obb> <folder>  its textures as two mod folders
//!   sonic4-l10n preview <data.cpk> <lang> <folder>
//!   sonic4-l10n fit     <data.cpk> <lang>        texts that had to be narrowed
//!   sonic4-l10n matrix  <out.csv>
//!   sonic4-l10n prompts <out.inc> <data.cpk>...   the runtime's table of button pictures
use sonic4_l10n::{catalog, glyphs, overlay, sdk, slot};
use std::{fs, path::Path};

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    let a: Vec<&str> = a.iter().map(String::as_str).collect();
    if let Err(e) = run(&a) {
        eprintln!("{e}");
        std::process::exit(1);
    }
}

fn run(a: &[&str]) -> Result<(), String> {
    let io = |e: std::io::Error| e.to_string();
    let build = |cpk: &str, lang: &str| {
        overlay::build(Path::new(cpk), lang)?.ok_or(format!("{lang} uses the retail textures"))
    };
    match a {
        ["build", cpk, lang, out, files @ ..] => {
            let files = files
                .iter()
                .map(|f| f.split_once('=').ok_or(format!("{f}: expected path=file")))
                .map(|f| f.map(|(p, f)| (p.to_string(), overlay::Content::File(f.into()))))
                .collect::<Result<_, _>>()?;
            let b = overlay::build_with(Path::new(cpk), lang, overlay::Extras { files, ..Default::default() })?
                .ok_or(format!("{lang} uses the retail textures"))?;
            let patch = b.patch.bytes()?;
            fs::write(out, &patch).map_err(io)?;
            fs::write(Path::new(out).with_extension("glyphs"), &b.glyphs).map_err(io)?;
            println!("{lang}: {} bytes, {} texts", patch.len(), b.report.drawn.len());
            b.report.missing.iter().for_each(|m| println!("missing: {m}"));
        }
        ["mods", cpk, lang, out, dirs @ ..] => {
            let dirs: Vec<_> = dirs.iter().map(Into::into).collect();
            let ready = sonic4_l10n::prepare_mods(Path::new(cpk), lang, Path::new(out), Default::default(), &dirs)?;
            println!("{}", ready.note);
            print!("{}", fs::read_to_string(Path::new(out).join(sonic4_l10n::MODS_REPORT)).map_err(io)?);
        }
        ["mod-new", dir, name @ ..] => {
            let dir = Path::new(dir);
            let folder = dir.file_name().map_or(String::new(), |n| n.to_string_lossy().into_owned());
            sdk::create(dir, name.first().copied().unwrap_or(&folder), "")?;
            println!("{}", dir.display());
        }
        ["mod-check", dir, cpk @ ..] => {
            let wrong = sdk::check(Path::new(dir), cpk.first().map(Path::new))?;
            if !wrong.is_empty() {
                return Err(wrong.join("\n"));
            }
            println!("nothing wrong was found");
        }
        ["mod-pack", dir, out] => sdk::pack(Path::new(dir), Path::new(out))?,
        ["extract", cpk, dir, only @ ..] => {
            println!("{} files", sdk::extract(Path::new(cpk), Path::new(dir), only.first().copied().unwrap_or(""))?);
        }
        ["phone", package, out] => {
            let from = fs::File::open(package).map_err(io)?;
            sonic4_l10n::mobile::convert(from, Path::new(out)).map_err(|e| format!("{e:?}"))?;
            println!("{:?} textures", sonic4_l10n::mobile::count());
        }
        ["classic", ply, out] => {
            let read = |n: &str| fs::read(Path::new(ply).join(n.rsplit('/').next().unwrap_or(n))).ok();
            sonic4_l10n::classic::extract(read, Path::new(out)).map_err(|e| format!("{e:?}"))?;
        }
        ["preview", cpk, lang, dir] => {
            fs::create_dir_all(dir).map_err(io)?;
            for (name, img) in build(cpk, lang)?.textures {
                let f = fs::File::create(Path::new(dir).join(format!("{name}.png"))).map_err(io)?;
                let mut e = png::Encoder::new(f, img.w as u32, img.h as u32);
                e.set_color(png::ColorType::Rgba);
                let px: Vec<u8> = img.px.iter().flatten().copied().collect();
                e.write_header().and_then(|mut w| w.write_image_data(&px)).map_err(|e| e.to_string())?;
            }
        }
        ["fit", cpk, lang] => {
            let r = build(cpk, lang)?.report;
            for d in r.drawn.iter().filter(|d| d.fit.condense < 0.9 || d.fit.size < 0.99 || d.fit.overflow) {
                println!(
                    "{lang} {:.2} {:.2}{} {} {} [{}]",
                    d.fit.condense,
                    d.fit.size,
                    if d.fit.overflow { " OVERFLOW" } else { "" },
                    d.texture,
                    d.id,
                    d.style
                );
            }
            r.missing.iter().for_each(|m| println!("{lang} missing: {m}"));
            r.no_glyph.iter().for_each(|m| println!("{lang} no glyph: {m}"));
        }
        ["prompts", out, archives @ ..] if !archives.is_empty() => {
            fs::write(out, glyphs::table(archives)?).map_err(io)?;
        }
        ["matrix", out] => {
            let q = |s: &str| format!("\"{}\"", s.replace('"', "\"\""));
            let mut csv = format!("id,context,original,{}\n", catalog::LANGUAGES.join(","));
            let all: Vec<_> = catalog::LANGUAGES.iter().map(|l| (l, catalog::texts(l).unwrap())).collect();
            for (id, src) in catalog::index() {
                csv += &format!("{id},{},{}", q(&src.context), q(&src.text));
                for (lang, texts) in &all {
                    let retail = !slot(lang).unwrap().redraw || **lang == "ja";
                    csv += &match texts.get(&id) {
                        Some(t) => format!(",{}", q(t)),
                        None if retail => ",[retail texture]".into(),
                        None => ",MISSING".into(),
                    };
                }
                csv.push('\n');
            }
            fs::write(out, csv).map_err(io)?;
        }
        _ => return Err("usage: sonic4-l10n build|mods|mod-new|mod-check|mod-pack|extract|preview|fit|matrix|prompts ... (see the source)".into()),
    }
    Ok(())
}
