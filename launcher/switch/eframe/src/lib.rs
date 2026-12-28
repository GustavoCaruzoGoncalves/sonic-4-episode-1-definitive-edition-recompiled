//! What the launcher needs from eframe, whose window layer (winit) does not exist on the
//! Switch. The loop that calls it is in `launcher/switch/host`.

pub use egui;

pub struct CreationContext<'a> {
    pub egui_ctx: egui::Context,
    pub _life: std::marker::PhantomData<&'a ()>,
}

impl CreationContext<'_> {
    pub fn new(egui_ctx: egui::Context) -> Self {
        Self { egui_ctx, _life: std::marker::PhantomData }
    }
}

#[derive(Default)]
pub struct Frame(());

pub trait App {
    fn ui(&mut self, ui: &mut egui::Ui, frame: &mut Frame);

    fn clear_color(&self, _visuals: &egui::Visuals) -> [f32; 4] {
        [0.0, 0.0, 0.0, 1.0]
    }

    fn raw_input_hook(&mut self, _ctx: &egui::Context, _raw: &mut egui::RawInput) {}
}
