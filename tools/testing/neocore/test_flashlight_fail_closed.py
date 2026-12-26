# SPDX-License-Identifier: GPL-3.0-or-later
"""Contract test for fail-closed flashlight enable failures."""

from pathlib import Path


class FlashlightModel:
    def __init__(self, sinks=1):
        self.sinks = sinks
        self.fled_en = 0
        self.disable_pending = 0
        self.off_work_pending = False
        self.timer_armed = False
        self.thermal_active = False
        self.torch_active = False
        self.fail_off_once = False

    def off(self, sinks):
        self.timer_armed = False
        self.thermal_active = False
        self.torch_active = False
        if self.fail_off_once:
            self.fail_off_once = False
            self.disable_pending |= sinks
            self.off_work_pending = True
            return -110
        self.fled_en &= ~sinks
        self.disable_pending &= ~sinks
        self.off_work_pending = bool(self.disable_pending)
        return 0

    def enable_fail_closed(self, sinks, fail_enable=False):
        self.fled_en |= sinks
        if not fail_enable:
            self.timer_armed = True
            self.thermal_active = True
            self.torch_active = True
            return 0
        ret = -110
        self.off(sinks)
        return ret

    def retry_off(self):
        if self.disable_pending:
            self.off(self.disable_pending)

    def second_enable(self, sinks):
        if self.disable_pending & sinks:
            return -16
        return self.enable_fail_closed(sinks)


def assert_safe_after_failed_enable(model, sinks):
    assert model.timer_armed is False
    assert model.thermal_active is False
    assert model.torch_active is False
    assert (model.fled_en & sinks) == 0 or model.disable_pending & sinks


def main():
    source = Path(__file__).parents[3] / "drivers/misc/mediatek/flashlight/flashlights-mt6360.c"
    text = source.read_text()
    assert "mt6360_enable_fail_closed_locked" in text
    assert text.count("mt6360_enable_fail_closed_locked(sinks)") == 2

    for sinks in (1, 2, 3):
        model = FlashlightModel(sinks)
        assert model.enable_fail_closed(sinks, fail_enable=True) == -110
        assert_safe_after_failed_enable(model, sinks)
        assert model.disable_pending == 0

        model = FlashlightModel(sinks)
        model.fail_off_once = True
        assert model.enable_fail_closed(sinks, fail_enable=True) == -110
        assert_safe_after_failed_enable(model, sinks)
        assert model.disable_pending == sinks
        assert model.off_work_pending
        assert model.second_enable(sinks) == -16
        model.retry_off()
        assert model.disable_pending == 0
        assert model.fled_en == 0
        assert model.enable_fail_closed(sinks) == 0

    print("PASS flashlight fail-closed contract")


if __name__ == "__main__":
    main()
