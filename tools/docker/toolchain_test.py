#!/usr/bin/env vpython3
# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

"""Verify checkout-specific Node/pnpm selection without host installation."""

import unittest

import create_container as tools


class ToolchainTests(unittest.TestCase):
    def package(self, node=">=24.16.0 <27.0.0", pnpm=">=11.11.0"):
        return {
            "devEngines": {
                "runtime": {"name": "node", "version": node},
                "packageManager": {"name": "pnpm", "version": pnpm},
            }
        }

    def test_current_checkout_selects_minimum_versions(self):
        self.assertEqual(
            tools.toolchain_versions(self.package()),
            {"node": "24.16.0", "pnpm": "11.11.0"},
        )

    def test_another_checkout_uses_legacy_engines(self):
        self.assertEqual(
            tools.toolchain_versions(
                {"engines": {"node": ">=22.16.0 <23.0.0", "pnpm": "10.11.0"}}
            ),
            {"node": "22.16.0", "pnpm": "10.11.0"},
        )

    def test_development_engines_override_legacy_values(self):
        package = self.package()
        package["engines"] = {"node": "22.16.0", "pnpm": "10.11.0"}
        self.assertEqual(tools.toolchain_versions(package)["node"], "24.16.0")

    def test_exact_pnpm_pin_overrides_range_and_accepts_integrity_hash(self):
        package = self.package(pnpm=">=10.11.0 || >=11.11.0")
        package["packageManager"] = "pnpm@11.12.0+sha512.abcdef"
        self.assertEqual(tools.toolchain_versions(package)["pnpm"], "11.12.0")

    def test_incompatible_or_wrong_package_manager_pin_is_rejected(self):
        for pin in ("pnpm@10.11.0", "npm@11.11.0", "pnpm@latest"):
            with self.subTest(pin=pin), self.assertRaises(RuntimeError):
                tools.toolchain_versions(
                    {**self.package(), "packageManager": pin}
                )

    def test_range_operators_and_alternatives(self):
        for requirement, expected in (
            ("24.16.0", "24.16.0"),
            (">24.16.0 <=24.16.1", "24.16.1"),
            ("^24.16.0", "24.16.0"),
            ("~24.16.0", "24.16.0"),
            (">=24.16.0 <24.16.0 || >=25.1.0", "25.1.0"),
            ("^0.2.3 >=0.2.5", "0.2.5"),
        ):
            with self.subTest(requirement=requirement):
                self.assertEqual(tools.minimum_version(requirement), expected)


if __name__ == "__main__":
    unittest.main()
