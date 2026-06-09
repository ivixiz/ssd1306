#![no_std]
#![no_main]

use core::{
    cell::RefCell,
    fmt::Write,
    sync::atomic::{AtomicU32, Ordering},
};
use cortex_m::{
    interrupt::{free, Mutex},
    peripheral::{syst::SystClkSource, NVIC},
};
use cortex_m_rt::entry;
use panic_halt as _;
use ssd1306::{DisplayType, Fill, I2cInterface, OledInterface, SsdOled, WriteMode};
use stm32g4xx_hal::{
    gpio::{self, ExtiPin, Input, SignalEdge},
    i2c::I2cExt,
    prelude::*,
    pwr::{PwrExt, VoltageScale},
    rcc::{Config, PllConfig, PllMDiv, PllNMul, PllPDiv, PllQDiv, PllRDiv, PllSrc},
    stm32::{self, interrupt, Interrupt},
    time::RateExtU32,
};

#[allow(dead_code)]
mod libbenc;

use libbenc::{Action, ButtonLevel, EncButton, EncoderType, EngValue};

static MILLIS: AtomicU32 = AtomicU32::new(0);
static CALLBACKS: AtomicU32 = AtomicU32::new(0);

type EncoderDevice = EncButton<gpio::PB4<Input>, gpio::PB5<Input>, gpio::PB10<Input>>;

static ENCODER: Mutex<RefCell<Option<EncoderDevice>>> = Mutex::new(RefCell::new(None));

const PAGE_COUNT: u8 = 7;
const TEST_BITMAP: [u8; 8] = [0x3C, 0x42, 0xA5, 0x81, 0xA5, 0x99, 0x42, 0x3C];

#[derive(Clone, Copy)]
struct InputSnapshot {
    action: Action,
    turn: bool,
    dir: i8,
    turn_held: bool,
    fast: bool,
    fast_raw: u8,
    fast_step: u32,
    adaptive_step: u32,
    counter: i32,
    press: bool,
    click: bool,
    hold: bool,
    step: bool,
    release: bool,
    release_hold: bool,
    release_step: bool,
    has_clicks: bool,
    clicks: u8,
    pressing: bool,
    holding: bool,
    waiting: bool,
    busy: bool,
    press_ms: u32,
    hold_ms: u32,
    step_ms: u32,
    repeat_steps: u32,
    pressed_1s: bool,
    held_500ms: bool,
    stepped_500ms: bool,
    callbacks: u32,
}

struct AppState {
    page: u8,
    last_action: Action,
    last_action_at: u32,
    finalized_clicks: u8,
    number: EngValue,
    text_scale: u8,
    text_inverse: bool,
    text_auto_newline: bool,
    graphic_fill: Fill,
    graphic_phase: i16,
    bitmap_mode: WriteMode,
    contrast: u8,
    display_inverted: bool,
    flip_h: bool,
    flip_v: bool,
    power_on: bool,
    encoder_reverse: bool,
    encoder_type: EncoderType,
}

impl AppState {
    fn new() -> Self {
        let mut number = EngValue::default();
        number.constrain(500.0, -500.0, -3);
        number.set(250.0);
        Self {
            page: 0,
            last_action: Action::None,
            last_action_at: 0,
            finalized_clicks: 0,
            number,
            text_scale: 1,
            text_inverse: false,
            text_auto_newline: true,
            graphic_fill: Fill::Stroke,
            graphic_phase: 0,
            bitmap_mode: WriteMode::Add,
            contrast: 0x7F,
            display_inverted: false,
            flip_h: false,
            flip_v: false,
            power_on: true,
            encoder_reverse: false,
            encoder_type: EncoderType::Step4Low,
        }
    }
}

#[cortex_m_rt::exception]
fn SysTick() {
    MILLIS.fetch_add(1, Ordering::Relaxed);
}

fn button_callback() {
    CALLBACKS.fetch_add(1, Ordering::Relaxed);
}

fn encoder_exti(mask: u32) {
    // Clear first so an edge arriving while this handler runs remains pending.
    unsafe {
        (*stm32::EXTI::ptr()).pr1().write(|w| w.bits(mask));
    }

    let now = MILLIS.load(Ordering::Relaxed);
    free(|cs| {
        if let Some(enc) = ENCODER.borrow(cs).borrow_mut().as_mut() {
            let _ = enc.tick_isr(now);
        }
    });
}

#[interrupt]
fn EXTI4() {
    encoder_exti(1 << 4);
}

#[interrupt]
fn EXTI9_5() {
    encoder_exti(1 << 5);
}

fn action_name(action: Action) -> &'static str {
    match action {
        Action::None => "-",
        Action::Press => "PRESS",
        Action::Hold => "HOLD",
        Action::Step => "STEP",
        Action::Release => "RELEASE",
        Action::Click => "CLICK",
        Action::Clicks => "CLICKS",
        Action::Turn => "TURN",
        Action::ReleaseHold => "REL-H",
        Action::ReleaseHoldClicks => "REL-HC",
        Action::ReleaseStep => "REL-S",
        Action::ReleaseStepClicks => "REL-SC",
        Action::Timeout => "TIMEOUT",
    }
}

fn encoder_type_name(encoder_type: EncoderType) -> &'static str {
    match encoder_type {
        EncoderType::Step4Low => "4L",
        EncoderType::Step4High => "4H",
        EncoderType::Step2 => "2",
        EncoderType::Step1 => "1",
    }
}

fn next_encoder_type(encoder_type: EncoderType) -> EncoderType {
    match encoder_type {
        EncoderType::Step4Low => EncoderType::Step4High,
        EncoderType::Step4High => EncoderType::Step2,
        EncoderType::Step2 => EncoderType::Step1,
        EncoderType::Step1 => EncoderType::Step4Low,
    }
}

fn fill_name(fill: Fill) -> &'static str {
    match fill {
        Fill::Clear => "CLR",
        Fill::Filled => "FILL",
        Fill::Stroke => "LINE",
    }
}

fn next_fill(fill: Fill) -> Fill {
    match fill {
        Fill::Stroke => Fill::Filled,
        Fill::Filled => Fill::Clear,
        Fill::Clear => Fill::Stroke,
    }
}

fn mode_name(mode: WriteMode) -> &'static str {
    match mode {
        WriteMode::Add => "ADD",
        WriteMode::Subtract => "SUB",
        WriteMode::Replace => "REPL",
    }
}

fn next_mode(mode: WriteMode, direction: i8) -> WriteMode {
    match (mode, direction > 0) {
        (WriteMode::Add, true) | (WriteMode::Replace, false) => WriteMode::Subtract,
        (WriteMode::Subtract, true) | (WriteMode::Add, false) => WriteMode::Replace,
        (WriteMode::Replace, true) | (WriteMode::Subtract, false) => WriteMode::Add,
    }
}

fn change_page(page: u8, direction: i8) -> u8 {
    (i16::from(page) + i16::from(direction)).rem_euclid(i16::from(PAGE_COUNT)) as u8
}

fn render<IF: OledInterface>(
    oled: &mut SsdOled<IF, 512>,
    app: &AppState,
    input: InputSnapshot,
    now: u32,
) -> Result<(), IF::Error> {
    oled.invert_text(false);
    oled.auto_println(false);
    oled.set_text_mode(WriteMode::Replace);
    oled.set_scale(1)?;
    oled.clear()?;
    oled.home()?;

    match app.page {
        0 => {
            let _ = write!(oled, "1/7 ENCODER H+TURN");
            oled.set_cursor(0, 8)?;
            let _ = write!(oled, "cnt={} dir={:+}", input.counter, input.dir);
            oled.set_cursor(0, 16)?;
            let _ = write!(oled, "fast={} raw={}", input.fast as u8, input.fast_raw);
            oled.set_cursor(0, 24)?;
            let _ = write!(
                oled,
                "{} R{} S{} A{}",
                encoder_type_name(app.encoder_type),
                app.encoder_reverse as u8,
                input.fast_step,
                input.adaptive_step
            );
        }
        1 => {
            let action = if now.wrapping_sub(app.last_action_at) < 1_500 {
                action_name(app.last_action)
            } else {
                "-"
            };
            let _ = write!(oled, "2/7 BUTTON EVENTS");
            oled.set_cursor(0, 8)?;
            let _ = write!(
                oled,
                "{} c{} cb{}",
                action, app.finalized_clicks, input.callbacks
            );
            let event_bits = (input.press as u8)
                | ((input.click as u8) << 1)
                | ((input.hold as u8) << 2)
                | ((input.step as u8) << 3)
                | ((input.release as u8) << 4)
                | ((input.release_hold as u8) << 5)
                | ((input.release_step as u8) << 6);
            let state_bits = (input.pressing as u8)
                | ((input.holding as u8) << 1)
                | ((input.waiting as u8) << 2)
                | ((input.busy as u8) << 3);
            let duration_bits = (input.pressed_1s as u8)
                | ((input.held_500ms as u8) << 1)
                | ((input.stepped_500ms as u8) << 2);
            oled.set_cursor(0, 16)?;
            let _ = write!(
                oled,
                "E{:02X} S{:X} D{:X}",
                event_bits, state_bits, duration_bits
            );
            oled.set_cursor(0, 24)?;
            let _ = write!(
                oled,
                "{}ms h{} s{} n{}",
                input.press_ms, input.hold_ms, input.step_ms, input.repeat_steps
            );
        }
        2 => {
            let _ = write!(oled, "3/7 ENG VALUE");
            oled.set_cursor(0, 8)?;
            oled.set_scale(2)?;
            let _ = write!(oled, "{:.2}{}", app.number.mant(), app.number.prefix());
            oled.set_scale(1)?;
            oled.set_cursor(0, 24)?;
            let _ = write!(
                oled,
                "step={} e{} s{}",
                input.adaptive_step, app.number.v.exp3, app.number.v.sign
            );
        }
        3 => {
            if app.text_scale < 4 {
                let _ = write!(
                    oled,
                    "4/7 TEXT x{} I{} A{}",
                    app.text_scale, app.text_inverse as u8, app.text_auto_newline as u8
                );
                oled.set_cursor(0, 8)?;
            } else {
                oled.home()?;
            }
            oled.set_scale(app.text_scale)?;
            oled.invert_text(app.text_inverse);
            oled.auto_println(app.text_auto_newline);
            if app.text_scale == 4 {
                oled.print_str("Aя")?;
            } else {
                oled.print_str("Rust Ёж: Привет UTF-8 wrap")?;
            }
            oled.invert_text(false);
            oled.auto_println(false);
        }
        4 => {
            let _ = write!(
                oled,
                "5/7 GRAPH {} p{}",
                fill_name(app.graphic_fill),
                app.graphic_phase
            );
            let phase = app.graphic_phase;
            oled.dot(2, 10, true)?;
            oled.line_h(31, 0, 127, true)?;
            oled.line_v(0, 8, 31, true)?;
            oled.line(4, 30, 32 + phase, 9, true)?;
            oled.rect(36, 9, 62, 29, Fill::Stroke)?;
            oled.circle(76, 19, 10, app.graphic_fill)?;
            oled.round_rect(90, 9, 126, 30, app.graphic_fill)?;
        }
        5 => {
            let _ = write!(oled, "6/7 BITMAP {}", mode_name(app.bitmap_mode));
            oled.draw_bitmap_mode(2, 10, &TEST_BITMAP, 8, 8, false, app.bitmap_mode)?;
            oled.draw_bitmap(16, 12, &TEST_BITMAP, 8, 8, true)?;
            oled.rect(30, 9, 47, 26, Fill::Filled)?;
            oled.draw_bitmap_mode(35, 14, &TEST_BITMAP, 8, 8, false, WriteMode::Subtract)?;
            oled.draw_bitmap_mode(55, 11, &TEST_BITMAP, 8, 8, false, WriteMode::Replace)?;
            oled.set_text_mode(WriteMode::Add);
            oled.set_cursor(70, 9)?;
            oled.print_str("ADD")?;
            oled.set_text_mode(WriteMode::Replace);
            oled.set_cursor(70, 20)?;
            oled.print_str("REPL")?;

            let buffer = oled.buffer_mut();
            for x in 123..128 {
                for page in 0..4 {
                    buffer[x * 4 + page] = if (x + page) & 1 == 0 { 0xAA } else { 0x55 };
                }
            }
            let nonzero = oled.buffer().iter().filter(|&&byte| byte != 0).count();
            oled.set_cursor(96, 0)?;
            let _ = write!(oled, "N{}", nonzero);
        }
        _ => {
            let _ = write!(oled, "7/7 OLED HARDWARE");
            oled.set_cursor(0, 8)?;
            let _ = write!(
                oled,
                "C{} I{} H{} V{}",
                app.contrast, app.display_inverted as u8, app.flip_h as u8, app.flip_v as u8
            );
            oled.set_cursor(0, 16)?;
            let _ = write!(oled, "clicks: I/H/V");
            oled.set_cursor(0, 24)?;
            let _ = write!(oled, "hold power={} ", app.power_on as u8);
        }
    }

    if app.page == 6 {
        oled.update_region(0, 0, 127, 31)
    } else {
        oled.update()
    }
}

#[entry]
fn main() -> ! {
    let cp = cortex_m::Peripherals::take().unwrap();
    let dp = stm32::Peripherals::take().unwrap();
    let rcc = dp.RCC.constrain();
    let pwr_cfg = dp
        .PWR
        .constrain()
        .vos(VoltageScale::Range1 { enable_boost: true })
        .freeze();
    let pll_cfg = PllConfig {
        mux: PllSrc::HSI,
        m: PllMDiv::DIV_4,
        n: PllNMul::MUL_85,
        p: Some(PllPDiv::DIV_2),
        q: Some(PllQDiv::DIV_2),
        r: Some(PllRDiv::DIV_2),
    };
    let mut rcc = rcc.freeze(Config::pll().pll_cfg(pll_cfg).boost(true), pwr_cfg);
    let syscfg = dp.SYSCFG;
    let mut exti = dp.EXTI;

    let mut systick = cp.SYST;
    systick.set_clock_source(SystClkSource::Core);
    systick.set_reload(rcc.clocks.core_clk.raw() / 1_000 - 1);
    systick.clear_current();
    systick.enable_interrupt();
    systick.enable_counter();

    let gpioa = dp.GPIOA.split(&mut rcc);
    let gpiob = dp.GPIOB.split(&mut rcc);
    let mut led = gpioa.pa5.into_push_pull_output();

    let mut enc_a = gpiob.pb4.into_pull_up_input();
    let mut enc_b = gpiob.pb5.into_pull_up_input();
    let enc_button = gpiob.pb10.into_pull_down_input();

    // HAL 0.1.0 SysCfgExt::constrain() passes a stack address to its
    // bit-band helper, so enable SYSCFG and route PB4/PB5 through PAC.
    unsafe {
        (*stm32::RCC::ptr())
            .apb2enr()
            .modify(|_, w| w.syscfgen().enabled());
    }
    cortex_m::asm::dsb();
    syscfg
        .exticr2()
        .modify(|_, w| unsafe { w.exti4().bits(1).exti5().bits(1) });

    enc_a.trigger_on_edge(&mut exti, SignalEdge::RisingFalling);
    enc_b.trigger_on_edge(&mut exti, SignalEdge::RisingFalling);
    enc_a.enable_interrupt(&mut exti);
    enc_b.enable_interrupt(&mut exti);
    enc_a.clear_interrupt_pending_bit();
    enc_b.clear_interrupt_pending_bit();

    let mut enc = EncButton::new(enc_a, enc_b, enc_button, ButtonLevel::ActiveHigh);
    enc.init().unwrap();
    enc.set_fast_timeout(120);
    enc.set_fast_step_timeout(40);
    enc.set_enc_isr(true);
    enc.button_mut().set_button_level(ButtonLevel::ActiveHigh);
    enc.button_mut().set_debounce_timeout(50);
    enc.button_mut().set_click_timeout(500);
    enc.button_mut().set_hold_timeout(600);
    enc.button_mut().set_step_timeout(200);
    enc.button_mut().set_timeout(1_000);
    enc.button_mut().attach(button_callback);
    free(|cs| ENCODER.borrow(cs).replace(Some(enc)));

    NVIC::unpend(Interrupt::EXTI4);
    NVIC::unpend(Interrupt::EXTI9_5);
    unsafe {
        NVIC::unmask(Interrupt::EXTI4);
        NVIC::unmask(Interrupt::EXTI9_5);
    }

    let scl = gpiob
        .pb8
        .into_alternate_open_drain::<4>()
        .internal_pull_up(true);
    let sda = gpiob
        .pb9
        .into_alternate_open_drain::<4>()
        .internal_pull_up(true);
    let i2c = dp.I2C1.i2c((sda, scl), 400_u32.kHz(), &mut rcc);
    let mut oled =
        SsdOled::<_, 512>::new(I2cInterface::new(i2c, 0x3C), DisplayType::SSD1306_128x32);

    oled.init().unwrap();
    oled.set_contrast(0x7F).unwrap();

    let mut app = AppState::new();
    let mut last_draw = 0;
    let mut dirty = true;
    loop {
        let now = MILLIS.load(Ordering::Relaxed);
        let input = free(|cs| {
            let mut encoder = ENCODER.borrow(cs).borrow_mut();
            let enc = encoder.as_mut().unwrap();
            enc.tick(now).unwrap();
            let button = enc.button();
            InputSnapshot {
                action: enc.get_action(now),
                turn: enc.turn(),
                dir: enc.dir(),
                turn_held: enc.turn_held(),
                fast: enc.fast(),
                fast_raw: enc.fstep_raw(),
                fast_step: enc.fstep(),
                adaptive_step: enc.fstep_for(app.number.v.mant.unsigned_abs(), 3),
                counter: enc.encoder().counter,
                press: button.press(),
                click: button.click(),
                hold: button.hold(),
                step: button.step(),
                release: button.release(),
                release_hold: button.release_hold(),
                release_step: button.release_step(),
                has_clicks: button.has_clicks(),
                clicks: button.get_clicks(),
                pressing: button.pressing(),
                holding: button.holding(),
                waiting: button.waiting(),
                busy: button.busy(),
                press_ms: button.press_for(now).unwrap_or(0),
                hold_ms: button.hold_for(now).unwrap_or(0),
                step_ms: button.step_for(now).unwrap_or(0),
                repeat_steps: button.get_steps(now),
                pressed_1s: button.pressed_for(now, 1_000),
                held_500ms: button.held_for(now, 500),
                stepped_500ms: button.stepped_for(now, 500),
                callbacks: CALLBACKS.load(Ordering::Relaxed),
            }
        });

        if input.action != Action::None {
            app.last_action = input.action;
            app.last_action_at = now;
            dirty = true;
        }

        if input.turn {
            dirty = true;
            if input.turn_held {
                app.page = change_page(app.page, input.dir);
            } else {
                match app.page {
                    2 => {
                        let delta = if input.dir > 0 {
                            input.adaptive_step as i32
                        } else {
                            -(input.adaptive_step as i32)
                        };
                        free(|cs| {
                            let encoder = ENCODER.borrow(cs).borrow();
                            encoder.as_ref().unwrap().kstep(&mut app.number, delta);
                        });
                    }
                    3 => {
                        app.text_scale =
                            (i16::from(app.text_scale) + i16::from(input.dir)).clamp(1, 4) as u8;
                    }
                    4 => {
                        app.graphic_phase =
                            (app.graphic_phase + i16::from(input.dir)).rem_euclid(25);
                    }
                    5 => {
                        app.bitmap_mode = next_mode(app.bitmap_mode, input.dir);
                    }
                    6 => {
                        app.contrast = if input.dir > 0 {
                            app.contrast.saturating_add(8)
                        } else {
                            app.contrast.saturating_sub(8)
                        };
                        oled.set_contrast(app.contrast).unwrap();
                    }
                    _ => {}
                }
            }
        }

        if input.has_clicks {
            app.finalized_clicks = input.clicks;
            dirty = true;
            match app.page {
                0 => match input.clicks {
                    1 => {
                        app.encoder_reverse = !app.encoder_reverse;
                        free(|cs| {
                            ENCODER
                                .borrow(cs)
                                .borrow_mut()
                                .as_mut()
                                .unwrap()
                                .set_enc_reverse(app.encoder_reverse);
                        });
                    }
                    2 => {
                        app.encoder_type = next_encoder_type(app.encoder_type);
                        free(|cs| {
                            ENCODER
                                .borrow(cs)
                                .borrow_mut()
                                .as_mut()
                                .unwrap()
                                .set_enc_type(app.encoder_type);
                        });
                    }
                    3 => {
                        free(|cs| {
                            ENCODER
                                .borrow(cs)
                                .borrow_mut()
                                .as_mut()
                                .unwrap()
                                .encoder_mut()
                                .counter = 0;
                        });
                    }
                    _ => {
                        app.encoder_reverse = false;
                        app.encoder_type = EncoderType::Step4Low;
                        free(|cs| {
                            let mut encoder = ENCODER.borrow(cs).borrow_mut();
                            let enc = encoder.as_mut().unwrap();
                            enc.set_enc_reverse(false);
                            enc.set_enc_type(EncoderType::Step4Low);
                        });
                    }
                },
                2 => match input.clicks {
                    1 => app.number.set(0.0),
                    2 => app.number.set(250.0),
                    _ => app.number.set(-250.0),
                },
                3 => match input.clicks {
                    1 => app.text_inverse = !app.text_inverse,
                    2 => app.text_auto_newline = !app.text_auto_newline,
                    _ => {
                        app.text_inverse = false;
                        app.text_auto_newline = true;
                    }
                },
                4 => {
                    for _ in 0..input.clicks {
                        app.graphic_fill = next_fill(app.graphic_fill);
                    }
                }
                5 => {
                    for _ in 0..input.clicks {
                        app.bitmap_mode = next_mode(app.bitmap_mode, 1);
                    }
                }
                6 => match input.clicks {
                    1 => {
                        app.display_inverted = !app.display_inverted;
                        oled.invert_display(app.display_inverted).unwrap();
                    }
                    2 => {
                        app.flip_h = !app.flip_h;
                        oled.flip_h(app.flip_h).unwrap();
                    }
                    3 => {
                        app.flip_v = !app.flip_v;
                        oled.flip_v(app.flip_v).unwrap();
                    }
                    _ => {
                        app.display_inverted = false;
                        app.flip_h = false;
                        app.flip_v = false;
                        oled.invert_display(false).unwrap();
                        oled.flip_h(false).unwrap();
                        oled.flip_v(false).unwrap();
                    }
                },
                _ => {}
            }
        }

        if app.page == 6 && input.hold {
            app.power_on = !app.power_on;
            oled.set_power(app.power_on).unwrap();
            dirty = true;
        }

        if input.pressing || !app.power_on {
            led.set_high();
        } else {
            led.set_low();
        }

        if !dirty && now.wrapping_sub(last_draw) < 40 {
            continue;
        }
        last_draw = now;
        dirty = false;
        render(&mut oled, &app, input, now).unwrap();
    }
}
