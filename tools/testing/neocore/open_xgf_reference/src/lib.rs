// SPDX-License-Identifier: GPL-2.0-only

const N: usize = 8;
const Q: i64 = 4096;
const MAX_INPUT: i64 = 0x1ff_ffff;

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Predictor {
    pub learn_rate: i64,
    pub beta: i64,
    pub epsilon: i64,
    pub alpha: i64,
    pub mu: i64,
    pub one: i64,
    pub l: [i64; N],
    pub w: [i64; N],
    pub rmsprop: [i64; N],
    pub nabla: [i64; N],
    pub rho: [i64; N],
    pub x_record: [i64; N],
    pub acc_x: i64,
    pub acc_xx: [i64; N + 1],
    pub xt_last: i64,
    pub xt_last_valid: bool,
    pub record_idx: usize,
    pub ar_error_diff: i64,
    pub ar_coeff_sum: i64,
    pub ar_coeff_enable: bool,
    pub ar_coeff_frames: usize,
    pub coeff_shift: i32,
    pub t: usize,
    pub ar_coeff_valid: bool,
    pub invalid_th: u32,
    pub invalid_input_cnt: u32,
    pub invalid_negative_output_cnt: u32,
    pub skip_grad_update_cnt: u32,
    pub rmsprop_initialized: bool,
    pub x_record_initialized: bool,
    pub err_code: i32,
    acc_idx: usize,
}

impl Default for Predictor {
    fn default() -> Self {
        Self {
            learn_rate: 12,
            beta: 0xe66,
            epsilon: 1,
            alpha: 0x800,
            mu: 0,
            one: Q,
            l: [0x800, 0x400, 0x200, 0x100, 0x80, 0x40, 0x20, 0x10],
            w: [0x73, 0xbf, 0x13f, 0x213, 0x375, 0x5c3, 0x99a, 0x1000],
            rmsprop: [0; N],
            nabla: [0; N],
            rho: [0; N],
            x_record: [0; N],
            acc_x: 0,
            acc_xx: [0; N + 1],
            xt_last: 0,
            xt_last_valid: false,
            record_idx: 0,
            ar_error_diff: 0x400,
            ar_coeff_sum: 0xb33,
            ar_coeff_enable: true,
            ar_coeff_frames: 200,
            coeff_shift: 12,
            t: 0,
            ar_coeff_valid: false,
            invalid_th: 5,
            invalid_input_cnt: 0,
            invalid_negative_output_cnt: 0,
            skip_grad_update_cnt: 8,
            rmsprop_initialized: false,
            x_record_initialized: false,
            err_code: 0,
            acc_idx: 0,
        }
    }
}

fn history_index(p: &Predictor, lag: usize) -> usize {
    (p.record_idx + N - 1 - lag) & (N - 1)
}

fn shift(value: i128, amount: i32) -> i64 {
    let value = if amount >= 0 {
        let divisor = 1i128 << amount.min(62);
        if value < 0 {
            (value - divisor / 2) / divisor
        } else {
            (value + divisor / 2) / divisor
        }
    } else {
        value.saturating_mul(1i128 << (-amount).min(62))
    };
    value.clamp(i64::MIN as i128, i64::MAX as i128) as i64
}

fn sat_i64(value: i128) -> i64 {
    value.clamp(i64::MIN as i128, i64::MAX as i128) as i64
}

fn update_gradient(p: &mut Predictor, input: i64) {
    if p.skip_grad_update_cnt != 0 {
        return;
    }
    let error =
        (p.one as i128 - p.alpha as i128) * (p.xt_last as i128 - input as i128) - p.mu as i128;
    for i in 0..N {
        let index = (p.record_idx + N - 1 - i) & (N - 1);
        let lterm = shift(
            p.l[i] as i128 * p.alpha as i128 * p.w[i] as i128,
            p.coeff_shift,
        );
        let gradient = shift(
            lterm as i128 + error * p.x_record[index] as i128,
            p.coeff_shift,
        ) as i128;
        p.nabla[i] = sat_i64(gradient);
        let magnitude = gradient.abs();
        if !p.rmsprop_initialized {
            p.rmsprop[i] = sat_i64(magnitude);
        } else {
            let rms = p.rmsprop[i] as i128 * p.beta as i128
                + magnitude * (p.one as i128 - p.beta as i128);
            p.rmsprop[i] = shift(rms, p.coeff_shift);
        }
        let denominator = p.epsilon as i128 + p.rmsprop[i] as i128;
        if denominator > 0 {
            let delta = (gradient * p.alpha as i128) / denominator;
            p.l[i] = sat_i64(p.l[i] as i128 - delta);
        }
    }
    p.rmsprop_initialized = true;
}

fn fit(p: &mut Predictor) {
    let n = p.acc_idx as i128;
    if n == 0 {
        return;
    }
    let mean = p.acc_x as i128 / n;
    let mut r = [0i128; N];
    for (i, value) in r.iter_mut().enumerate() {
        *value = (p.acc_xx[i] as i128 - mean * p.acc_x as i128) / n;
    }
    let mut energy = r[0];
    if energy <= 0 {
        p.acc_x = 0;
        p.acc_xx = [0; N + 1];
        p.acc_idx = 0;
        return;
    }

    let mut a = [0i128; N];
    for order in 0..N {
        let mut weighted = r[order];
        for j in 0..order {
            weighted += a[j] * r[order - j - 1] / Q as i128;
        }
        let lambda = (-weighted * Q as i128 / energy).clamp(-(Q as i128), Q as i128);
        let mut next = [0i128; N];
        for j in 0..order {
            next[j] = a[j] - lambda * a[order - j - 1] / Q as i128;
        }
        next[order] = lambda;
        a = next;
        energy = energy * (Q as i128 - lambda * lambda / Q as i128) / Q as i128;
        if energy <= 0 {
            break;
        }
    }

    let scale = p.ar_error_diff as i128 * r[0];
    let residual = energy.max(0);
    p.ar_coeff_valid = scale > 0 && p.ar_coeff_sum as i128 * residual < scale;
    for (dst, src) in p.rho.iter_mut().zip(a) {
        *dst = src.clamp(i64::MIN as i128, i64::MAX as i128) as i64;
    }
    if p.ar_coeff_valid && p.invalid_input_cnt <= p.invalid_th {
        p.l = p.rho;
    }
    p.acc_x = 0;
    p.acc_xx = [0; N + 1];
    p.acc_idx = 0;
}

impl Predictor {
    pub fn predict(&mut self, mut input: i64) -> i64 {
        self.err_code = 0;
        if !(0..=MAX_INPUT).contains(&input) {
            self.err_code = 2;
            return 0;
        }
        if input == 0 {
            input = self.x_record[(self.record_idx + N - 1) & (N - 1)];
            self.invalid_input_cnt = self.invalid_input_cnt.saturating_add(1);
            self.skip_grad_update_cnt = N as u32;
        }
        update_gradient(self, input);
        let index = self.record_idx & (N - 1);
        self.x_record[index] = input;
        self.record_idx = (self.record_idx + 1) & (N - 1);
        self.t = (self.t + 1).min(N);
        self.x_record_initialized = self.t >= N;

        if self.x_record_initialized && self.ar_coeff_enable {
            self.acc_x = self.acc_x.saturating_add(input);
            self.acc_xx[0] = self.acc_xx[0].saturating_add(input.saturating_mul(input));
            for lag in 1..N {
                let sample = self.x_record[history_index(self, lag)];
                self.acc_xx[lag] = self.acc_xx[lag].saturating_add(sample.saturating_mul(input));
            }
            self.acc_idx += 1;
            if self.acc_idx >= self.ar_coeff_frames && self.skip_grad_update_cnt == 0 {
                fit(self);
            }
        }

        let mut weighted = 0i128;
        for lag in 0..N {
            weighted += self.l[lag] as i128 * self.x_record[history_index(self, lag)] as i128;
        }
        let result = shift(weighted, self.coeff_shift);
        if result < 0 {
            self.err_code = 1;
            self.invalid_negative_output_cnt = self.invalid_negative_output_cnt.saturating_add(1);
            return self.xt_last;
        }
        self.xt_last = result;
        self.xt_last_valid = true;
        self.skip_grad_update_cnt = self.skip_grad_update_cnt.saturating_sub(1);
        result
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stock_initial_state_is_preserved() {
        let p = Predictor::default();
        assert_eq!(p.learn_rate, 12);
        assert_eq!(p.beta, 0xe66);
        assert_eq!(p.w, [0x73, 0xbf, 0x13f, 0x213, 0x375, 0x5c3, 0x99a, 0x1000]);
        assert_eq!(p.skip_grad_update_cnt, 8);
    }

    #[test]
    fn invalid_inputs_fail_closed() {
        let mut p = Predictor::default();
        assert_eq!(p.predict(-1), 0);
        assert_eq!(p.err_code, 2);
        assert_eq!(p.predict(MAX_INPUT + 1), 0);
        assert_eq!(p.predict(0), 0);
        assert_eq!(p.invalid_input_cnt, 1);
    }

    #[test]
    fn history_becomes_live_after_eight_samples() {
        let mut p = Predictor::default();
        for value in 1..=7 {
            p.predict(value);
            assert!(!p.x_record_initialized);
        }
        p.predict(8);
        assert!(p.x_record_initialized);
        assert!(p.xt_last_valid);
    }

    #[test]
    fn coefficient_shift_matches_stock_fixed_point_direction() {
        let mut p = Predictor::default();
        assert_eq!(p.predict(100_000), 50_000);
    }

    #[test]
    fn predictor_stays_bounded_for_large_samples() {
        let mut p = Predictor::default();
        for _ in 0..240 {
            let result = p.predict(100_000);
            assert!(result >= 0);
        }
        assert!(p.acc_idx < p.ar_coeff_frames);
    }
}
