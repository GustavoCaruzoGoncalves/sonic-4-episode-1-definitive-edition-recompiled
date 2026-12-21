use std::env;
use std::fs::File;
use std::io::Write;
use std::path::PathBuf;

/// Generates an original Sonic-inspired Golden Ring + Deep Sonic Blue application icon (.ico)
/// and embeds it into the Windows executable via winresource.
fn main() {
    println!("cargo:rerun-if-changed=build.rs");

    let out_dir = PathBuf::from(env::var("OUT_DIR").expect("OUT_DIR not set"));
    let ico_path = out_dir.join("sonic4_launcher.ico");

    if let Err(e) = generate_sonic_ring_ico(&ico_path) {
        println!("cargo:warning=Failed to generate icon: {e}");
        return;
    }

    if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("windows") {
        let mut res = winresource::WindowsResource::new();
        res.set_icon(ico_path.to_str().unwrap());
        res.set("ProductName", "Sonic 4 Recomp Launcher");
        res.set(
            "FileDescription",
            "Sonic the Hedgehog 4: Episode I — Native Windows Launcher",
        );
        res.set(
            "LegalCopyright",
            "Sonic 4 Recomp contributors (MIT). Not affiliated with SEGA or Sony.",
        );
        res.set(
            "ProductVersion",
            &env::var("CARGO_PKG_VERSION").unwrap_or_default(),
        );
        res.set("OriginalFilename", "Sonic4RecompLauncher.exe");
        if let Err(e) = res.compile() {
            println!("cargo:warning=winresource compile failed: {e}");
        }
    }
}

fn generate_sonic_ring_ico(path: &PathBuf) -> std::io::Result<()> {
    let sizes: &[u32] = &[16, 32, 48, 64];
    let mut images: Vec<(u32, Vec<u8>)> = Vec::new();

    for &size in sizes {
        let bmp_dib = render_ring_bmp_dib(size);
        images.push((size, bmp_dib));
    }

    let mut buf = Vec::new();
    // ICONDIR header
    buf.extend_from_slice(&0u16.to_le_bytes()); // reserved
    buf.extend_from_slice(&1u16.to_le_bytes()); // type = 1 (ICO)
    buf.extend_from_slice(&(images.len() as u16).to_le_bytes());

    let header_size = 6 + 16 * images.len();
    let mut offset = header_size as u32;

    for (size, data) in &images {
        let dim = if *size >= 256 { 0u8 } else { *size as u8 };
        buf.push(dim); // width
        buf.push(dim); // height
        buf.push(0); // color count
        buf.push(0); // reserved
        buf.extend_from_slice(&1u16.to_le_bytes()); // planes
        buf.extend_from_slice(&32u16.to_le_bytes()); // bpp
        buf.extend_from_slice(&(data.len() as u32).to_le_bytes());
        buf.extend_from_slice(&offset.to_le_bytes());
        offset += data.len() as u32;
    }

    for (_, data) in &images {
        buf.extend_from_slice(data);
    }

    let mut f = File::create(path)?;
    f.write_all(&buf)?;
    Ok(())
}

fn render_ring_bmp_dib(size: u32) -> Vec<u8> {
    let mut dib = Vec::new();
    let w = size as i32;
    let h = size as i32;

    // BITMAPINFOHEADER (40 bytes)
    dib.extend_from_slice(&40u32.to_le_bytes());
    dib.extend_from_slice(&w.to_le_bytes());
    dib.extend_from_slice(&(h * 2).to_le_bytes()); // height * 2 for XOR + AND mask
    dib.extend_from_slice(&1u16.to_le_bytes()); // planes
    dib.extend_from_slice(&32u16.to_le_bytes()); // bpp
    dib.extend_from_slice(&0u32.to_le_bytes()); // compression (BI_RGB)
    dib.extend_from_slice(&((size * size * 4) as u32).to_le_bytes());
    dib.extend_from_slice(&0i32.to_le_bytes());
    dib.extend_from_slice(&0i32.to_le_bytes());
    dib.extend_from_slice(&0u32.to_le_bytes());
    dib.extend_from_slice(&0u32.to_le_bytes());

    let cx = (size as f32 - 1.0) * 0.5;
    let cy = (size as f32 - 1.0) * 0.5;
    let max_r = size as f32 * 0.48;

    // Bottom-up BGRA pixels
    for y_inv in 0..size {
        let y = (size - 1 - y_inv) as f32;
        for x_i in 0..size {
            let x = x_i as f32;
            let dx = (x - cx) / max_r;
            let dy = (y - cy) / max_r;
            let dist = (dx * dx + dy * dy).sqrt();

            // Rounded badge background (deep Sonic blue gradient + electric edge)
            let corner_x = (dx.abs() - 0.62).max(0.0);
            let corner_y = (dy.abs() - 0.62).max(0.0);
            let badge_sdf = (corner_x * corner_x + corner_y * corner_y).sqrt() - 0.36;

            if badge_sdf > 0.04 {
                dib.extend_from_slice(&[0, 0, 0, 0]);
                continue;
            }

            let badge_alpha = ((0.04 - badge_sdf) / 0.08).clamp(0.0, 1.0);

            // Background: Deep Sonic Blue -> Electric Cobalt gradient
            let t = ((dy + 1.0) * 0.5).clamp(0.0, 1.0);
            let mut r = 10.0 + (1.0 - t) * 20.0;
            let mut g = 46.0 + (1.0 - t) * 76.0;
            let mut b = 148.0 + (1.0 - t) * 92.0;

            // Subtle electric rim glow
            if badge_sdf > -0.10 {
                let rim = ((badge_sdf + 0.10) / 0.10).clamp(0.0, 1.0);
                r += rim * 30.0;
                g += rim * 120.0;
                b += rim * 100.0;
            }

            // Speed-line diagonal highlight
            let diag = (dx * 0.7 - dy * 0.7).abs();
            if diag < 0.09 && dist < 0.85 {
                let s = (1.0 - diag / 0.09) * 0.25;
                r += s * 80.0;
                g += s * 170.0;
                b += s * 255.0;
            }

            // Golden Sonic Ring (outer radius ~0.70, inner radius ~0.40)
            let ring_mid = 0.55;
            let ring_half_w = 0.16;
            let ring_d = (dist - ring_mid).abs();
            if ring_d < ring_half_w + 0.06 {
                let ring_cov = ((ring_half_w + 0.04 - ring_d) / 0.08).clamp(0.0, 1.0);
                // Specular metallic gold shading
                let light = ((-dx * 0.6 - dy * 0.8) * 0.5 + 0.5).clamp(0.0, 1.0);
                let bevel = 1.0 - (ring_d / ring_half_w).clamp(0.0, 1.0);
                let gr = (210.0 + 45.0 * light + 25.0 * bevel).min(255.0);
                let gg = (155.0 + 75.0 * light + 30.0 * bevel).min(255.0);
                let gb = (18.0 + 55.0 * light * light + 20.0 * bevel).min(255.0);
                r = r * (1.0 - ring_cov) + gr * ring_cov;
                g = g * (1.0 - ring_cov) + gg * ring_cov;
                b = b * (1.0 - ring_cov) + gb * ring_cov;
            }

            dib.push(b.clamp(0.0, 255.0) as u8);
            dib.push(g.clamp(0.0, 255.0) as u8);
            dib.push(r.clamp(0.0, 255.0) as u8);
            dib.push((badge_alpha * 255.0).clamp(0.0, 255.0) as u8);
        }
    }

    // AND mask (1 bit per pixel, padded to 4-byte rows)
    let row_bytes = ((size + 31) / 32) * 4;
    dib.resize(dib.len() + (row_bytes * size) as usize, 0u8);
    dib
}
