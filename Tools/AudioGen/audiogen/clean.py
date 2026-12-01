"""Cleaning a generated clip before it is finished (Tools/AudioGen/README.md, "Cleaning"): the owner hears background
hiss, crackles and rumble in the model's output. numpy and scipy only.

* high-pass: rumble below 30 Hz goes (a 2nd-order Butterworth, forwards and backwards: no phase shift);
* de-click: single-sample spikes far above the sound around them are replaced by the local median;
* spectral gate (effects only): the hiss under the sound is measured per frequency in the clip's quietest moments and
  taken out wherever the sound does not rise above it, by at most `REDUCTION_DB`. An ambience loop (wind, rain) is
  itself a noise and gets only the first two.

`clean` returns the cleaned clip and what it measured before and after (`measure`): the hiss under the sound and the
sound's own body, in dBFS. A good cleaning lowers the floor and leaves the body where it was.
"""

import numpy as np
from scipy.ndimage import uniform_filter
from scipy.signal import butter, istft, medfilt, sosfiltfilt, stft

HIGH_PASS_HZ = 30.0
CLICK_SIGMA = 12.0      # a click stands this many robust deviations off the local median
REDUCTION_DB = 18.0     # the gate takes the hiss down by at most this much
GATE_OVER_NOISE = 1.8   # a bin counts as sound when it rises this many times above the hiss
NOISE_PERCENTILE = 20   # the hiss of a bin: its level in the quietest fifth of the frames
FRAME = 2048            # STFT frame (46 ms at 44.1 kHz), 75 % overlap

MODES = ("full", "light", "off")


def high_pass(audio, rate, hz=HIGH_PASS_HZ):
    sos = butter(2, hz, btype="highpass", fs=rate, output="sos")
    padding = min(audio.shape[1] - 1, 3 * rate // int(hz))
    return sosfiltfilt(sos, audio, axis=1, padlen=max(padding, 0)).astype(np.float32)


def declick(audio, rate):
    """Returns the clip without its isolated spikes and how many samples were replaced."""
    out = audio.copy()
    replaced = 0
    for channel in range(out.shape[0]):
        signal = out[channel]
        median = medfilt(signal, 7)
        residual = signal - median
        spread = 1.4826 * np.median(np.abs(residual)) + 1e-9
        clicks = np.abs(residual) > CLICK_SIGMA * spread
        # A click is short: a run longer than 2 ms is the sound itself (a knock), never touched.
        if clicks.any():
            edges = np.diff(np.concatenate(([0], clicks.astype(np.int8), [0])))
            starts, ends = np.flatnonzero(edges == 1), np.flatnonzero(edges == -1)
            limit = max(2, int(0.002 * rate))
            for start, end in zip(starts, ends):
                if end - start <= limit:
                    low, high = max(start - 1, 0), min(end + 1, signal.size)
                    signal[low:high] = median[low:high]
                    replaced += int(high - low)
    return out, replaced


def spectral_gate(audio, rate):
    """The hiss under the sound taken out per frequency, by at most REDUCTION_DB."""
    if audio.shape[1] < FRAME * 2:
        return audio
    floor = 10 ** (-REDUCTION_DB / 20)
    out = np.empty_like(audio)
    for channel in range(audio.shape[0]):
        _, _, spectrum = stft(audio[channel], fs=rate, nperseg=FRAME, noverlap=FRAME * 3 // 4)
        magnitude = np.abs(spectrum)
        noise = np.percentile(magnitude, NOISE_PERCENTILE, axis=1, keepdims=True)
        gain = np.clip((magnitude - GATE_OVER_NOISE * noise) / np.maximum(magnitude, 1e-12), 0.0, 1.0)
        gain = np.maximum(gain, floor)
        # Smoothed across neighbouring frames and frequencies: no "musical noise" twitter.
        gain = uniform_filter(gain, size=(3, 5), mode="nearest")
        _, signal = istft(spectrum * gain, fs=rate, nperseg=FRAME, noverlap=FRAME * 3 // 4)
        out[channel] = signal[: audio.shape[1]] if signal.size >= audio.shape[1] else np.pad(signal, (0, audio.shape[1] - signal.size))
    return out.astype(np.float32)


ACTIVE_DB = -60.0  # frames within this of the peak count as the sound's span (silent padding around it does not)


def _frames(audio, rate):
    mono = np.mean(np.atleast_2d(audio), axis=0)
    window = max(int(0.05 * rate), 1)
    if mono.size < window * 2:
        return None, 0.0
    frames = mono[: mono.size // window * window].reshape(-1, window)
    return np.sqrt(np.mean(frames ** 2, axis=1)), float(np.max(np.abs(mono)))


def measure(audio, rate):
    """{"floor": the hiss under the sound, "body": the sound itself}, in dBFS (before normalising, so before and after
    compare directly): the 10th and the 90th percentile of 50 ms levels over the sound's span (from its first frame
    within 60 dB of the peak to its last)."""
    rms, peak = _frames(audio, rate)
    if rms is None or peak <= 0:
        return {"floor": None, "body": None}
    active = np.flatnonzero(rms > peak * 10 ** (ACTIVE_DB / 20))
    span = rms[active[0]: active[-1] + 1] if active.size else rms

    def dbfs(level):
        return round(float(20 * np.log10(max(level, 1e-9))), 1)
    return {"floor": dbfs(np.percentile(span, 10)), "body": dbfs(np.percentile(span, 90))}


def clean(audio, rate, mode="full"):
    """The clip cleaned by `mode` ("full": all three, "light": no gate, "off": untouched) and what was measured."""
    if mode not in MODES:
        raise ValueError(f"cleaning mode must be one of {', '.join(MODES)}")
    audio = np.atleast_2d(np.asarray(audio, dtype=np.float32))
    info = {"mode": mode, "before_db": measure(audio, rate)}
    if mode == "off":
        info["after_db"] = info["before_db"]
        return audio, info
    cleaned = high_pass(audio, rate)
    cleaned, info["clicks_replaced"] = declick(cleaned, rate)
    if mode == "full":
        cleaned = spectral_gate(cleaned, rate)
    info["after_db"] = measure(cleaned, rate)
    return cleaned, info
