//! A rough look at picture.txt on a test picture, the same steps as in post_tonemap.comp and post_final.comp.

use iced::widget::image::Handle;

pub struct Photo {
    pub w: usize,
    pub h: usize,
    /// Linear light
    px: Vec<[f32; 3]>,
}

pub struct Look<'a> {
    pub get: &'a dyn Fn(&str) -> f32,
    pub tint: [f32; 3],
    pub shadow: [f32; 3],
}

fn to_linear(c: f32) -> f32 {
    if c <= 0.04045 { c / 12.92 } else { ((c + 0.055) / 1.055).powf(2.4) }
}

fn to_display(c: f32) -> f32 {
    if c <= 0.0031308 { c * 12.92 } else { 1.055 * c.powf(1. / 2.4) - 0.055 }
}

fn luma(c: [f32; 3]) -> f32 {
    c[0] * 0.299 + c[1] * 0.587 + c[2] * 0.114
}

impl Photo {
    /// A dim hall with a lamp and a window, drawn here so that nothing of Half-Life is shipped
    pub fn hall() -> Self {
        let (w, h) = (480usize, 270usize);
        let mut px = Vec::with_capacity(w * h);
        for y in 0..h {
            for x in 0..w {
                let (u, v) = ((x as f32 + 0.5) / w as f32 - 0.5, (y as f32 + 0.5) / h as f32 - 0.5);
                let (u, v) = (u * 1.78, v);
                let depth = (0.9 / u.abs().max(0.001)).min(0.45 / v.abs().max(0.001)).min(5.);
                let (wx, wy) = (u * depth, v * depth);
                let base = if depth >= 5. {
                    [0.35, 0.36, 0.38]
                } else if wy > 0.449 {
                    let t = ((wx * 4.).floor() + (depth * 3.).floor()) as i32 & 1;
                    if t == 0 { [0.34, 0.31, 0.26] } else { [0.26, 0.24, 0.21] }
                } else if wy < -0.449 {
                    [0.3, 0.31, 0.32]
                } else if (wy - 0.12).abs() < 0.03 {
                    [0.6, 0.3, 0.06]
                } else {
                    [0.36, 0.38, 0.36]
                };
                let lamp = |x: f32, y: f32, z: f32, c: [f32; 3], p: f32| {
                    let d = (wx - x).powi(2) + (wy - y).powi(2) + (depth - z).powi(2);
                    c.map(|c| c * p / (0.12 + d))
                };
                let (a, b) = (lamp(0., -0.42, 2.6, [1., 0.82, 0.55], 0.55), lamp(0.85, -0.1, 4.2, [0.5, 0.7, 1.], 0.5));
                let mut c = [0, 1, 2].map(|i| base[i] * (0.035 + a[i] + b[i]));
                if wy < -0.449 && (depth - 2.6).abs() < 0.25 && wx.abs() < 0.25 {
                    c = [6., 5.2, 3.8];
                }
                if depth >= 5. && u > 0.03 && u < 0.14 && v.abs() < 0.05 {
                    c = [2.6, 3.4, 4.6];
                }
                px.push(c);
            }
        }
        Self { w, h, px }
    }

    pub fn open(path: &std::path::Path) -> Option<Self> {
        let img = image::open(path).ok()?.thumbnail(480, 480).to_rgb8();
        let px = img.pixels().map(|p| p.0.map(|c| to_linear(c as f32 / 255.))).collect();
        Some(Self { w: img.width() as usize, h: img.height() as usize, px })
    }

    pub fn graded(&self, look: &Look) -> Handle {
        let g = look.get;
        let (w, h) = (self.w, self.h);
        // the eye
        let mean = (self.px.iter().map(|p| luma(*p).clamp(1e-3, 1e2).log2()).sum::<f32>() / self.px.len() as f32).exp2();
        let eye = if g("auto_exposure") != 0. { (0.12 / mean).clamp(g("exposure_min"), g("exposure_max").max(g("exposure_min"))) } else { 1. };
        let exposure = g("exposure") * eye;

        let bloom = g("bloom");
        let blurred = if bloom > 0. { blur(&self.px, w, h) } else { vec![] };
        let warm = g("temperature") * 0.25;
        let tint = [look.tint[0] * (1. + warm), look.tint[1], look.tint[2] * (1. - warm)];
        let lift = 1. - 0.5 * g("shadows");

        let mut shown: Vec<[f32; 3]> = Vec::with_capacity(self.px.len());
        for (i, p) in self.px.iter().enumerate() {
            let mut c = *p;
            if bloom > 0. {
                for k in 0..3 {
                    c[k] += (blurred[i][k] - c[k]) * bloom;
                }
            }
            c = c.map(|c| c * exposure);
            let l = luma(c);
            if l > 1e-6 && l < 0.18 {
                let m = (l / 0.18).powf(lift - 1.);
                c = c.map(|c| c * m);
            }
            shown.push(c.map(|v| to_display(((v * (v + 0.0245786)) / (v * (0.983729 * v + 0.432951) + 0.238081)).clamp(0., 1.))));
        }

        let (contrast, saturation, vignette, grain, lens) = (g("contrast"), g("saturation"), g("vignette"), g("grain"), g("lens"));
        let mut out = Vec::with_capacity(w * h * 4);
        let mut seed = 7u32;
        for y in 0..h {
            for x in 0..w {
                let (u, v) = ((x as f32 + 0.5) / w as f32 - 0.5, (y as f32 + 0.5) / h as f32 - 0.5);
                let d = u * u + v * v;
                let mut c = shown[y * w + x];
                if lens > 0. {
                    let at = |s: f32| {
                        let k = 1. + s * d * lens * 0.04;
                        let (x, y) = (((u * k + 0.5) * w as f32) as usize, ((v * k + 0.5) * h as f32) as usize);
                        shown[y.min(h - 1) * w + x.min(w - 1)]
                    };
                    c[0] = at(1.)[0];
                    c[2] = at(-1.)[2];
                }
                for k in 0..3 {
                    c[k] *= tint[k];
                }
                let l = luma(c);
                let dark = {
                    let t = (l / 0.5).clamp(0., 1.);
                    1. - t * t * (3. - 2. * t)
                };
                let edge = ((d - 0.1) / 0.45).clamp(0., 1.);
                let edge = 1. - vignette * edge * edge * (3. - 2. * edge);
                seed = seed.wrapping_mul(1664525).wrapping_add(1013904223);
                let noise = ((seed >> 16) as f32 / 65535. - 0.5) * grain * (1. - 0.5 * l);
                for k in 0..3 {
                    let s = l + (c[k] - l) * saturation;
                    let s = ((s - 0.5) * contrast + 0.5).max(0.) + look.shadow[k] * dark * dark * 0.35;
                    out.push(((s * edge + noise).clamp(0., 1.) * 255.) as u8);
                }
                out.push(255);
            }
        }
        Handle::from_rgba(w as u32, h as u32, out)
    }
}

fn blur(px: &[[f32; 3]], w: usize, h: usize) -> Vec<[f32; 3]> {
    let r = (w / 24).max(1) as isize;
    let pass = |src: &[[f32; 3]], across: bool| {
        let mut out = vec![[0.; 3]; src.len()];
        let (lines, length) = if across { (h, w) } else { (w, h) };
        let at = |l: usize, i: isize| {
            let i = i.clamp(0, length as isize - 1) as usize;
            if across { l * w + i } else { i * w + l }
        };
        for l in 0..lines {
            let mut sum = [0.; 3];
            for i in -r..=r {
                let p = src[at(l, i)];
                for k in 0..3 {
                    sum[k] += p[k];
                }
            }
            for i in 0..length as isize {
                out[at(l, i)] = sum.map(|s| s / (2 * r + 1) as f32);
                let (a, b) = (src[at(l, i + r + 1)], src[at(l, i - r)]);
                for k in 0..3 {
                    sum[k] += a[k] - b[k];
                }
            }
        }
        out
    };
    let a = pass(&pass(px, true), false);
    pass(&pass(&a, true), false)
}
