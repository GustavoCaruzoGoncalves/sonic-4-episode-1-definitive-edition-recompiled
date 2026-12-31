//! Texture packs for the WiiWare version, as its emulator takes them: `tex1_128x128_m_<hash>_14.png`,
//! named after the original picture. Most are the same pictures as here, at another size. The
//! character has another model there, with its textures laid out otherwise: only its colours pass.

use crate::dds;
use crate::raster::Image;

/// What a picture is for: the file it takes the place of, or the one that takes its colours.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Use {
    Whole(&'static str),
    Colours(&'static str, &'static [Pair]),
}

/// Where the same colour is in this version's picture and in the other: parts of the width and height.
pub type Pair = ((f32, f32), (f32, f32));

const BODY: &[Pair] = &[((0.3, 0.5), (0.4, 0.6)), ((0.87, 0.55), (0.92, 0.1))];
const SHOES: &[Pair] = &[((0.4, 0.55), (0.88, 0.76)), ((0.87, 0.92), (0.755, 0.31))];

macro_rules! places {
    ($($hash:literal $kind:ident $path:literal $($more:ident)?;)*) => {
        &[$(($hash, Use::$kind($path $(, $more)?))),*]
    };
}

const PLACES: &[(&str, Use)] = places! {
    "1f2ad8f299505582" Colours "G_COM/PLY/SON_TEX.AMB/CHR_SONIC_BODY01_DIF.DDS" BODY;
    "8ec0b1ddcd4ae686" Colours "G_COM/PLY/SON_TEX.AMB/CHR_SONIC_SHOES_DIF.DDS" SHOES;
    "a571fbc70a756b65" Colours "G_COM/PLY/SSON_TEX.AMB/CHR_SSONIC_BODY01_DIF.DDS" BODY;
    "f8943eedb09a1372" Colours "G_COM/PLY/SSON_TEX.AMB/CHR_SSONIC_SHOES_DIF.DDS" SHOES;
    "f917441ef3116b88" Whole "G_COM/PLY/SON_TEX.AMB/CHR_SONIC_EYE_DIF_L.DDS";
    "6780e2e4e4b01e40" Whole "G_COM/PLY/SON_TEX.AMB/CHR_SONIC_EYE_DIF_R.DDS";
    "6e47c66ef3dde6ca" Whole "G_COM/PLY/SON_TEX.AMB/CHR_SONIC_SPIN_DEF.DDS";
    "bacf476444cc0891" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_FIX.AMB/G_FIX_ICON_SONIC.DDS";
    "7587330685e275bb" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_FIX.AMB/G_FIX_ICON_TIME.DDS";
    "6236ca26222066d9" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_FIX.AMB/G_FIX_TAB_SCORE.DDS";
    "b96ea1754f928600" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_FIX.AMB/G_FIX_NUM_B.DDS";
    "f6af1de2d4e38cc3" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_FIX.AMB/G_FIX_NUM_C.DDS";
    "1a8763f9954f536c" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_RSLT.AMB/G_RSLT_TEXT_SONIC.DDS";
    "1db33ee3774966e0" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_RSLT_US.AMB/G_RSLT_TEXT_TIME_US.DDS";
    "18d37b28b88dcd98" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_RSLT_US.AMB/G_RSLT_TEXT_RING_US.DDS";
    "2361321c16e73d65" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_RSLT_US.AMB/G_RSLT_TEXT_MADE_US.DDS";
    "5575552fbc619337" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_RSLT_US.AMB/G_RSLT_TEXT_THRO_US.DDS";
    "d7bbe0fe6d510e8a" Whole "G_COM/CPIT/CPIT_MAIN.AMB/G_RSLT_US.AMB/G_RSLT_TEXT_ACT_US.DDS";
    "ec3578cbcfc5c617" Whole "G_COM/CPIT/CPIT_STARTDEMO.AMB/G_START_US.AMB/G_START_TEX_ACT_US.DDS";
    "f793a2516e37fca6" Whole "G_COM/CPIT/CPIT_STARTDEMO.AMB/G_START.AMB/G_START_TEX_ZONE.DDS";
    "abaed23639a6ee6f" Whole "G_COM/CPIT/CPIT_STARTDEMO.AMB/G_START.AMB/G_START_TEX_Z1.DDS";
    "12f1762827775002" Whole "G_COM/CPIT/CPIT_STARTDEMO.AMB/G_START.AMB/G_START_NUM_A.DDS";
    "62222109f2aed0cf" Whole "G_COM/EFF/EFF_CMN.AMB/EFF_CMN_TEX.AMB/SPIN_BODY1.DDS";
    "2fdd9582b67eba5b" Whole "G_COM/EFF/EFF_CMN.AMB/EFF_CMN_TEX.AMB/SPIN_BODY2.DDS";
    "56b45ac0cc239bfc" Whole "G_COM/EFF/EFF_CMN.AMB/EFF_CMN_TEX.AMB/SPIN1.DDS";
    "21abf51adbfc61a7" Whole "G_COM/EFF/EFF_CMN.AMB/EFF_CMN_TEX.AMB/SPIN4.DDS";
    "e8f6592453b9f42a" Whole "G_COM/EFF/EFF_CMN.AMB/EFF_CMN_TEX.AMB/SPIN_D1.DDS";
    "6ae0309a04592dd0" Whole "G_COM/EFF/EFF_CMN.AMB/EFF_CMN_TEX.AMB/HATTACK2.DDS";
    "64f85abda84364b3" Whole "G_COM/EFF/EFF_CMN.AMB/EFF_CMN_TEX.AMB/TARGET0.DDS";
    "da59b665b5d9bbd2" Whole "G_COM/EFF/EFF_CMN.AMB/EFF_CMN_TEX_MD_RD.AMB/SONIC_FOOT.DDS";
    "92589f3da125a4e6" Whole "G_COM/GMK/GMK_GOAL_PNL_TEX.AMB/GMK_GOAL_PNL.DDS";
    "1bd4a304610b2553" Whole "G_COM/GMK/GMK_ITEM_TEX.AMB/GMK_ITEM.DDS";
    "956a77f3cd0f2a7f" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_ANM00.DDS";
    "f3d340d8832b23aa" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_ANM01.DDS";
    "e5faf7151ef2b279" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_ANM02.DDS";
    "6921ced3048cebc2" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_ANM03.DDS";
    "5ebc38d3e438cb22" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_ANM04.DDS";
    "2dcafacb842e0937" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_ANM05.DDS";
    "a390ed081fef74d7" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_ANM06.DDS";
    "147c79afd93ca018" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_ANM07.DDS";
    "c6baf13571f0e964" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_LOGO01.DDS";
    "3139c0ed427e2c5e" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_LOGO02.DDS";
    "7109c91b35f378bc" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_LOGO03.DDS";
    "420fcea91fd6799f" Whole "DEMO/TITLE/D_TITLEOP.AMB/D_TITLE_OP.AMB/D_TITLE_OP_LOGO04.DDS";
    "7a9526678a981d83" Whole "DEMO/TITLE/D_TITLE.AMB/D_TITLE.AMB/D_TITLE_CUR.DDS";
    "7dfb274665472087" Whole "DEMO/LOGO/D_LOGO_SEGA_US_EU.AMB/D_LOGO_SEGA_US_EU.AMB/D_TITLE_LOGO_SEGA.DDS";
    "18b8861e38d97bdd" Whole "DEMO/LOGO/D_LOGO_SONIC.AMB/D_LOGO_SONIC.AMB/D_TITLE_LOGO_SONICTEAM.DDS";
    "197316833e6c5304" Whole "DEMO/STGSLCT/D_STGSLCT.AMB/D_STGSLCT.AMB/D_STGSLCT_ICON_SONIC.DDS";
    "514b0e4bcbc0eaaa" Whole "DEMO/STGSLCT/D_STGSLCT.AMB/D_STGSLCT.AMB/D_STGSLCT_ARROW01.DDS";
    "2e778a91152d8839" Whole "DEMO/STGSLCT/D_STGSLCT.AMB/D_STGSLCT.AMB/D_STGSLCT_ARROW03.DDS";
    "290bad9ec908eca4" Whole "DEMO/STGSLCT/D_STGSLCT.AMB/D_STGSLCT.AMB/D_STGSLCT_TEX_Z1_1_JP.DDS";
    "f7afc651aa26eaf3" Whole "DEMO/STGSLCT/D_STGSLCT_US.AMB/D_STGSLCT_US.AMB/D_STGSLCT_TEX_SCORE_US.DDS";
};

/// Whether a file has the name of a texture for that version.
pub fn is_texture(path: &str) -> bool {
    let name = path.rsplit(['/', '\\']).next().unwrap_or(path).to_ascii_lowercase();
    name.starts_with("tex1_") && [".png", ".dds"].iter().any(|e| name.ends_with(e))
}

/// What a texture for that version is here, if anything.
pub fn place(path: &str) -> Option<Use> {
    let name = path.rsplit(['/', '\\']).next()?.to_ascii_lowercase();
    let name = name.rsplit_once('.')?.0;
    // The smaller copies of a picture come in files of their own.
    let mut parts = name.split('_');
    if name.contains("_mip") {
        return None;
    }
    let hash = parts.find(|p| p.len() == 16 && p.bytes().all(|c| c.is_ascii_hexdigit()))?;
    PLACES.iter().find(|(h, _)| hash == *h).map(|(_, u)| *u)
}

fn sample(img: &Image, at: (f32, f32)) -> [f32; 3] {
    let (r, mut sum, mut n) = ((img.w / 100).max(1) as i64, [0f32; 3], 0f32);
    let (x, y) = ((at.0 * img.w as f32) as i64, (at.1 * img.h as f32) as i64);
    for dy in -r..=r {
        for dx in -r..=r {
            let p = img.get((x + dx).clamp(0, img.w as i64 - 1) as usize, (y + dy).clamp(0, img.h as i64 - 1) as usize);
            (0..3).for_each(|c| sum[c] += p[c] as f32);
            n += 1.0;
        }
    }
    sum.map(|s| s / n)
}

/// `old` with the colours that `new`, a picture of that version, has for the same things.
pub fn colours(old: &[u8], new: &[u8], pairs: &[Pair]) -> Option<Vec<u8>> {
    let new = if new.starts_with(b"DDS ") { new.to_vec() } else { dds::from_picture(new)? };
    let (new, mut img) = (dds::picture(&new)?, dds::picture(old)?);
    let swaps: Vec<([f32; 3], [f32; 3])> = pairs.iter().map(|(a, b)| (sample(&img, *a), sample(&new, *b))).collect();
    for p in &mut img.px {
        let own = [p[0] as f32, p[1] as f32, p[2] as f32];
        let far = |from: &[f32; 3]| (0..3).map(|c| (own[c] - from[c]).powi(2)).sum::<f32>().sqrt();
        let Some((from, to)) = swaps.iter().min_by(|a, b| far(&a.0).total_cmp(&far(&b.0))) else { continue };
        // All of it near the colour, less of it where it blends into another.
        let part = ((120.0 - far(from)) / 60.0).clamp(0.0, 1.0);
        (0..3).for_each(|c| p[c] = (own[c] + (to[c] - from[c]) * part).round().clamp(0.0, 255.0) as u8);
    }
    Some(dds::from_image(&img))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_of_the_emulator() {
        assert_eq!(place("S1/WSNE8P/tex1_64x64_e8f6592453b9f42a_5.png"), Some(Use::Whole("G_COM/EFF/EFF_CMN.AMB/EFF_CMN_TEX.AMB/SPIN_D1.DDS")));
        assert!(matches!(place("tex1_128x128_m_1F2AD8F299505582_14.PNG"), Some(Use::Colours(_, BODY))));
        assert_eq!(place("tex1_128x128_m_1f2ad8f299505582_14_mip1.png"), None);
        assert_eq!(place("tex1_640x480_d86101f099e1f243_4.png"), None);
        assert!(is_texture("a/tex1_640x480_d86101f099e1f243_4.png") && !is_texture("a/texture.png"));
        for (i, (h, _)) in PLACES.iter().enumerate() {
            assert!(h.len() == 16 && PLACES[i + 1..].iter().all(|(o, _)| o != h), "{h}");
        }
    }

    #[test]
    fn only_the_colours_change() {
        let make = |f: fn(usize, usize) -> [u8; 4]| {
            let mut i = Image::new(64, 64);
            (0..64 * 64).for_each(|n| i.px[n] = f(n % 64, n / 64));
            dds::from_image(&i)
        };
        let old = make(|x, _| if x < 32 { [0, 0, 255, 255] } else { [255, 255, 255, 255] });
        let new = make(|_, _| [255, 0, 0, 255]);
        let out = dds::picture(&colours(&old, &new, &[((0.2, 0.5), (0.5, 0.5))]).unwrap()).unwrap();
        assert_eq!((out.get(4, 4), out.get(60, 60)), ([255, 0, 0, 255], [255, 255, 255, 255]));
    }
}
