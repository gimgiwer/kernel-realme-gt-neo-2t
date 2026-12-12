# SPDX-License-Identifier: GPL-2.0-only
"""Pure model controls and opt-in checks of pinned public GPL source snapshots."""

import os
import unittest
from dataclasses import replace
from pathlib import Path

import mode_contract as m


class TestHostModel(unittest.TestCase):
    # Abstract arithmetic fixtures. Not clocks or settings for any real panel.
    def setUp(self):
        self.a = m.Mode(120, 1, 2, 3, 40, 1, 2, 3, 50)
        self.b = replace(self.a, clock=240)
        self.panel = {self.a: 60, self.b: 120}
        _, self.conn = m.get_modes(self.panel)

    def test_rounding(self):
        self.assertEqual(self.a.reported(), 60)
        self.assertEqual(replace(self.a, clock=121).reported(), 61)

    def test_zero_divisor(self):
        with self.assertRaises(ValueError):
            replace(self.a, htotal=0).reported()

    def test_same_frequency_does_not_imply_same_mode(self):
        other = replace(self.a, hskew=1)
        self.assertEqual(other.reported(), self.a.reported())
        with self.assertRaises(ValueError):
            m.resolve(self.panel, m.Connector((other, self.b)), 0)

    def test_reversal_changes_recovery_not_identity(self):
        other = m.Connector((self.b, self.a))
        self.assertFalse(m.recovery_index_zero(self.panel, other))
        self.assertEqual(m.mode_switch(self.panel, other, 0, 1), (120, 60))

    def test_wrong_nominal_is_not_silently_matched(self):
        with self.assertRaisesRegex(ValueError, "conflicts"):
            m.ext_param_set({self.a: 61, self.b: 120}, self.conn, 0)

    def test_same_index_is_not_a_transition(self):
        with self.assertRaises(ValueError):
            m.mode_switch(self.panel, self.conn, 1, 1)


@unittest.skipUnless(
    "PANEL_STOCK" in os.environ or "PANEL_TARGET" in os.environ,
    "public source integration: set PANEL_STOCK and PANEL_TARGET",
)
class TestContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (os.environ.get("PANEL_STOCK") and os.environ.get("PANEL_TARGET")):
            raise ValueError("both PANEL_STOCK and PANEL_TARGET are required")
        cls.data = m.read_inputs(
            Path(os.environ["PANEL_STOCK"]),
            Path(os.environ["PANEL_TARGET"]),
            os.environ.get("PANEL_FLAT_TARGET") == "1",
        )
        cls.pvt, cls.ref = m.profiles(cls.data)

    def test_connector_present(self):
        for signature in m.callbacks(self.data).values():
            self.assertEqual(signature[1], "struct drm_connector*")

    def test_wrong_signature_rejected(self):
        fake = {
            **self.data,
            m.DRM: self.data[m.DRM].replace(
                "struct drm_connector *connector", "void *connector"
            ),
        }
        with self.assertRaises(ValueError):
            m.callbacks(fake)

    def test_both_modes_preserved(self):
        self.assertEqual(m.get_modes(self.pvt)[0], 2)
        self.assertEqual(m.report(self.pvt)["nominal_hz"], [60, 120])

    def test_same_size_not_identity(self):
        conn = m.get_modes(self.pvt)[1]
        a, b = conn.modes
        self.assertEqual((a.hdisplay, a.vdisplay), (b.hdisplay, b.vdisplay))
        self.assertNotEqual(m.resolve(self.pvt, conn, 0), m.resolve(self.pvt, conn, 1))

    def test_pvt_rates_rejected(self):
        conn = m.get_modes(self.pvt)[1]
        self.assertEqual([x.reported() for x in conn.modes], [59, 117])
        for i in (0, 1):
            with self.assertRaisesRegex(ValueError, "conflicts"):
                m.ext_param_set(self.pvt, conn, i)

    def test_positive_reference_mode_pairs(self):
        conn = m.get_modes(self.ref)[1]
        self.assertEqual(m.mode_switch(self.ref, conn, 0, 1), (60, 120))
        self.assertEqual(m.mode_switch(self.ref, conn, 1, 0), (120, 60))

    def test_order_and_recovery(self):
        for panel in [self.pvt, self.ref]:
            _, conn = m.get_modes(panel)
            rev = m.Connector(conn.modes[::-1])
            self.assertEqual(m.resolve(panel, rev, 0), 120)
            self.assertTrue(m.recovery_index_zero(panel, conn))
            self.assertFalse(m.recovery_index_zero(panel, rev))

    def test_duplicate_rejected(self):
        conn = m.get_modes(self.ref)[1]
        with self.assertRaises(ValueError):
            m.resolve(self.ref, m.Connector((conn.modes[0],) * 2), 0)

    def test_foreign_profile_rejected(self):
        conn = m.get_modes(self.ref)[1]
        with self.assertRaises(ValueError):
            m.ext_param_set(self.pvt, conn, 0)

    def test_invalid_index_and_missing_modes_rejected(self):
        conn = m.get_modes(self.pvt)[1]
        for c, i in [(conn, -1), (conn, 2), (m.Connector(()), 0)]:
            with self.assertRaises(ValueError):
                m.resolve(self.pvt, c, i)


if __name__ == "__main__":
    unittest.main()
