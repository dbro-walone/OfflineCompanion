//! Pointer and pose dynamics adapted from chanke17/KuroCat (MIT, 2026).
//! See third_party/kurocat/LICENSE and docs/native-motion.md.
//! No atlas layout, operating system calls or action scheduling in this module.

/// Keep the upstream notice in standalone binaries as well as source distributions.
pub const NOTICE: &str = include_str!("../third_party/kurocat/LICENSE");

#[derive(Clone, Copy, Default)]
struct Spring {
    value: f32,
    velocity: f32,
}

impl Spring {
    fn step(&mut self, dt: f32, target: f32, stiffness: f32, damping: f32) -> f32 {
        let force = (target - self.value) * stiffness;
        self.velocity += (force - self.velocity * damping) * dt;
        self.value += self.velocity * dt;
        self.value
    }
}

#[derive(Default)]
struct Hunt {
    target: f32,
    sustained: f32,
    remaining: f32,
    alert: Spring,
    dizzy: Spring,
    phase: f32,
}

impl Hunt {
    // Only physical pointer velocity contributes to this clock.
    fn step(&mut self, dt: f32, speed: f32, dragging: bool, petting: f32) -> (f32, f32) {
        if !dragging && self.remaining <= 0.0 && speed > 1500.0 && petting < 0.25 {
            let boost = ((speed - 1500.0) / 1800.0).min(1.0);
            self.target = (self.target + (0.40 + boost * 1.25) * dt).min(1.0);
        } else {
            self.target = (self.target - dt * 1.15).max(0.0);
        }

        if self.remaining <= 0.0 {
            if !dragging && self.target > 0.42 {
                self.sustained += dt;
                if self.sustained >= 10.0 {
                    self.remaining = 6.0;
                    self.sustained = 0.0;
                    self.target = 0.0;
                }
            } else {
                self.sustained = (self.sustained - dt * 1.5).max(0.0);
            }
        }
        let dizzy = if self.remaining > 0.0 {
            self.remaining = (self.remaining - dt).max(0.0);
            1.0
        } else {
            ((self.sustained - 6.8) / 3.2).clamp(0.0, 1.0) * 0.48
        };
        if dizzy > 0.0 {
            self.phase += dt * 7.5;
        }
        let amount = self.dizzy.step(dt, dizzy, 75.0, 14.0).clamp(0.0, 1.0);
        let alert = self.alert.step(dt, self.target, 85.0, 16.0).clamp(0.0, 1.0);
        (alert, amount)
    }
}

#[derive(Default, Clone, Copy)]
pub struct Sample {
    /// Absolute pointer and eye anchor, both in physical screen coordinates.
    pub cursor: Option<(i32, i32)>,
    pub anchor: (f32, f32),
    pub dpi: f32,
    pub dragging: bool,
    pub stroke: bool,
    pub input_tick: Option<u32>,
}

#[derive(Default, Clone, Copy, Debug, PartialEq)]
pub struct Pose {
    pub yaw: f32,
    pub pitch: f32,
    pub tilt: f32,
    pub gaze_x: f32,
    pub gaze_y: f32,
    pub dilation: f32,
    pub closure: f32,
    pub stretch: f32,
    pub swing: f32,
    pub breath: f32,
    pub lift: f32,
}

#[derive(Default)]
pub struct Motion {
    cursor: Option<(i32, i32)>,
    input_tick: Option<u32>,
    speed: f32,
    time: f32,
    next_blink: f32,
    seed: u32,
    stroke: f32,
    hold: f32,
    dragging: bool,
    hunt: Hunt,
    yaw: Spring,
    pitch: Spring,
    tilt: Spring,
    eye_x: Spring,
    eye_y: Spring,
    pupil: Spring,
    lift: Spring,
    swing: Spring,
    squash: Spring,
    nod: Spring,
}

fn direction(x: f32, y: f32) -> (f32, f32) {
    let (x, y) = (x / 290.0, y / 260.0);
    let length = x.hypot(y).max(1.0);
    (x / length, y / length)
}

impl Motion {
    fn blink(&mut self, alert: f32) -> f32 {
        if self.next_blink == 0.0 {
            self.next_blink = self.time + 2.6;
        }
        let elapsed = self.time - self.next_blink;
        if elapsed < 0.0 {
            return 0.0;
        }
        if elapsed >= 0.14 {
            self.seed = self.seed.wrapping_mul(1664525).wrapping_add(1013904223);
            self.next_blink = self.time + 2.6 + 3.0 * (self.seed as f32 / u32::MAX as f32);
            return 0.0;
        }
        if alert >= 0.35 || self.stroke >= 0.3 {
            return 0.0;
        }
        (elapsed / 0.14 * std::f32::consts::PI).sin()
    }

    pub fn advance(&mut self, elapsed: f32, sample: Sample) -> Pose {
        if !elapsed.is_finite() || elapsed <= 0.0 || elapsed > 0.25 {
            *self = Self::default();
            return Pose::default();
        }
        let dt = elapsed.min(0.04);
        self.time += dt;
        let dpi = sample.dpi.max(0.5);
        let mut delta = (0.0, 0.0);
        let mut look = (0.0, 0.0);
        if let Some((x, y)) = sample.cursor {
            if let Some((px, py)) = self.cursor {
                delta = ((x as f32 - px as f32) / dpi, (y as f32 - py as f32) / dpi);
            }
            let dx = (x as f32 - sample.anchor.0) / dpi;
            let dy = (y as f32 - sample.anchor.1) / dpi;
            look = direction(dx, dy);
        }
        let distance = delta.0.hypot(delta.1);
        let released = self.dragging && !sample.dragging;
        if sample.cursor.is_none() || released || sample.dragging || distance > 800.0 {
            self.speed = 0.0;
        } else if distance > 0.0 {
            self.speed = (distance / elapsed).min(4500.0);
        } else {
            self.speed *= 0.82_f32.powf((dt * 60.0).max(1.0));
            if self.speed < 0.5 {
                self.speed = 0.0;
            }
        }
        // A changed last-input timestamp with a stationary pointer is a beat,
        // not a physical key. It never contributes to hunting or dizziness.
        if let (Some(old), Some(new)) = (self.input_tick, sample.input_tick)
            && old != new
            && distance == 0.0
            && self.speed < 50.0
            && !sample.dragging
        {
            self.nod.velocity = (self.nod.velocity + 44.0).min(110.0);
            self.squash.velocity = (self.squash.velocity - 1.3).max(-2.4);
        }
        self.input_tick = sample.input_tick;
        self.cursor = sample.cursor;
        self.dragging = sample.dragging;
        if sample.stroke && !sample.dragging && (0.5..50.0).contains(&distance) {
            self.stroke = (self.stroke + (distance / 26.0).min(0.35) + 0.08).min(1.0);
            self.hold = 0.28;
        } else if self.hold > 0.0 {
            self.hold -= dt;
        } else {
            self.stroke = (self.stroke - dt * 1.4).max(0.0);
        }

        let (hunt, dizzy) = self.hunt.step(dt, self.speed, sample.dragging, self.stroke);
        let (sin, cos) = self.hunt.phase.sin_cos();
        let x = look.0 * (1.0 - dizzy) + sin * dizzy;
        let y = look.1 * (1.0 - dizzy) + cos * dizzy;
        let stiffness = 88.0 + hunt * 75.0;
        let damping = 14.5 + hunt * 4.5;
        let yaw = self.yaw.step(dt, x, stiffness, damping);
        let pitch = self.pitch.step(dt, y, stiffness, damping);
        let tilt = yaw * (0.11 + hunt * 0.05) - yaw * pitch * 0.04;
        let target = if sample.dragging { 1.0 } else { 0.0 };
        let lift = self.lift.step(dt, target, 190.0, 17.0);
        let lift = lift.clamp(0.0, 1.0);
        let swing = if sample.dragging {
            0.92 * (delta.0 / 18.0).tanh()
        } else {
            0.0
        };
        if released {
            self.squash.velocity -= 2.4;
            self.nod.velocity += 78.0;
        }
        let squash = -hunt * 0.11 + lift * 0.16;
        let nod = self.nod.step(dt, 0.0, 210.0, 18.0);
        Pose {
            yaw,
            pitch,
            tilt: self.tilt.step(dt, tilt, 130.0, 16.0),
            gaze_x: self.eye_x.step(dt, x * 0.88, 210.0 + hunt * 80.0, 21.0),
            gaze_y: self.eye_y.step(dt, y * 0.85, 210.0 + hunt * 80.0, 21.0),
            dilation: self.pupil.step(dt, hunt * 0.24, 150.0, 18.0),
            closure: self.blink(hunt).max(self.stroke),
            stretch: self.squash.step(dt, squash, 280.0, 18.0).clamp(-0.15, 0.16),
            swing: self.swing.step(dt, swing, 92.0, 7.4) * lift + sin * dizzy * 0.48,
            breath: (self.time * 2.1).sin() * 1.6 + nod,
            lift,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn close(left: f32, right: f32) {
        assert!((left - right).abs() < 0.0001, "{left} != {right}");
    }

    #[test]
    fn matches_cpp_hunt_dizzy_trace() {
        // Golden samples from shared/HuntDizzy.hpp, plugin mood off.
        let mut hunt = Hunt::default();
        for frame in 1..=680 {
            let speed = if frame <= 420 { 3600.0 } else { 0.0 };
            let (alert, dizzy) = hunt.step(0.025, speed, false, 0.0);
            match frame {
                16 => close(alert, 0.40024665),
                300 => {
                    close(hunt.sustained, 7.2500186);
                    assert!(dizzy > 0.0 && dizzy < 0.07);
                }
                411 => {
                    close(hunt.remaining, 5.975);
                    close(alert, 0.9468751);
                }
                460 => close(hunt.remaining, 4.75),
                680 => {
                    close(hunt.remaining, 0.0);
                    close(dizzy, 0.0);
                }
                _ => {}
            }
        }
    }

    fn pointer(x: i32, y: i32) -> Sample {
        Sample {
            cursor: Some((x, y)),
            dpi: 1.0,
            ..Sample::default()
        }
    }

    #[test]
    fn eyes_lead_head_and_follow_negative_displays() {
        let mut motion = Motion::default();
        let mut sample = pointer(-1620, -400);
        sample.anchor = (-2200.0, 120.0);
        sample.dpi = 2.0;
        let pose = motion.advance(0.025, sample);
        assert!(pose.gaze_x > pose.yaw && pose.yaw > 0.0);
        assert!(pose.gaze_y < pose.pitch && pose.pitch < 0.0);
        let (x, y) = direction(290.0, -260.0);
        close(x.hypot(y), 1.0);
        close(x, -y);
        close(motion.speed, 0.0);
    }

    #[test]
    fn stopped_pointer_and_window_motion_cannot_sustain_hunting() {
        let mut motion = Motion::default();
        for i in 0..50 {
            motion.advance(0.025, pointer((i % 2) * 140, 0));
        }
        assert!(motion.hunt.target > 0.9);
        for i in 0..500 {
            let mut sample = pointer(140, 0);
            sample.anchor.0 = i as f32 * 80.0;
            sample.input_tick = Some(i);
            motion.advance(0.025, sample);
        }
        close(motion.speed, 0.0);
        close(motion.hunt.target, 0.0);
        close(motion.hunt.remaining, 0.0);
    }

    #[test]
    fn shaking_while_dragging_does_not_build_dizziness() {
        let mut motion = Motion::default();
        for i in 0..500 {
            let mut sample = pointer(i * 100, 0);
            sample.dragging = true;
            motion.advance(0.025, sample);
        }
        assert!(motion.swing.value > 0.8);
        close(motion.hunt.target, 0.0);
        close(motion.hunt.remaining, 0.0);
        for _ in 0..100 {
            motion.advance(0.025, Sample::default());
        }
        close(motion.lift.value, 0.0);
        close(motion.squash.value, 0.0);
    }

    #[test]
    fn petting_closes_eyes_and_decays_without_retriggering() {
        let mut motion = Motion::default();
        for i in 0..6 {
            let mut sample = pointer(i * 6, 0);
            sample.stroke = true;
            motion.advance(0.025, sample);
        }
        assert!(motion.stroke > 0.95);
        for _ in 0..55 {
            motion.advance(0.025, pointer(30, 0));
        }
        close(motion.stroke, 0.0);
    }

    #[test]
    fn resume_after_a_pause_or_invalid_clock_is_neutral() {
        let mut motion = Motion::default();
        for dt in [0.5, f32::NAN, 0.0] {
            motion.advance(0.025, pointer(10, 0));
            assert_eq!(motion.advance(dt, pointer(200, 0)), Pose::default());
            motion.advance(0.025, pointer(450, 0));
            close(motion.speed, 0.0);
        }
    }

    #[test]
    fn cursor_teleport_does_not_trigger_alert_and_maximum_speed_is_bounded() {
        let mut motion = Motion::default();
        motion.advance(0.025, pointer(-1600, 30));
        motion.advance(0.025, pointer(1600, 30));
        close(motion.speed, 0.0);
        motion.advance(0.025, pointer(1800, 30));
        close(motion.speed, 4500.0);
        assert!(motion.hunt.target > 0.0);
    }

    #[test]
    fn blink_is_suppressed_when_locked_on_and_returns_at_rest() {
        let mut motion = Motion::default();
        let mut idle = Motion::default();
        let mut blinked = false;
        for frame in 0..140 {
            let locked = motion.advance(0.025, pointer((frame % 2) * 90, 0));
            close(locked.closure, 0.0);
            blinked |= idle.advance(0.025, Sample::default()).closure > 0.48;
        }
        assert!(blinked);
    }

    #[test]
    fn repeated_input_ticks_do_not_fabricate_beats() {
        let mut motion = Motion::default();
        let mut sample = pointer(0, 0);
        sample.input_tick = Some(u32::MAX);
        motion.advance(0.025, sample);
        motion.advance(0.025, sample);
        close(motion.nod.value, 0.0);
        sample.input_tick = Some(0);
        motion.advance(0.025, sample);
        assert!(motion.nod.value > 0.0);
        close(motion.hunt.target, 0.0);
    }
}
