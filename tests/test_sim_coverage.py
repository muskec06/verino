"""Every PWM output an example drives is checked in each board's Simora scenario.

A servo on an ESP32 ran at 4 kHz in the simulator for weeks because only the LED's PWM was expected there
(Simora's LEDC model ignored REF_TICK). Each passing scenario of an example must expect as many distinct
PWM pins as the example drives; twins (`-fail.yaml`) are exempt.
"""
import re
from pathlib import Path

import yaml

EXAMPLES = Path(__file__).resolve().parents[1] / "examples"


def pwm_outputs(example: Path) -> int:
    """PWM outputs in the example's sources: vr::Pwm objects, and the distinct pins of analogWrite/tone."""
    text = "".join(p.read_text() for p in sorted((example / "src").rglob("*.cpp")))
    objects = len(re.findall(r"\bvr::Pwm\s+\w+\s*[{(]", text))
    arduino = set(re.findall(r"\b(?:analogWrite|tone)\s*\(\s*(\w+)", text))
    return objects + len(arduino)


def expected_pwm_pins(scenario: dict) -> set:
    return {s["expect"]["pwm"]["pin"] for s in scenario.get("steps", [])
            if isinstance(s, dict) and isinstance(s.get("expect"), dict) and "pwm" in s["expect"]}


def gaps(example: Path) -> list:
    n = pwm_outputs(example)
    if not n:
        return []
    out = []
    for sc in sorted((example / "sim").glob("scenario-*.yaml")):
        if sc.stem.endswith("-fail"):
            continue
        seen = expected_pwm_pins(yaml.safe_load(sc.read_text()))
        if len(seen) < n:
            out.append(f"{sc.relative_to(EXAMPLES)}: {len(seen)} of {n} PWM outputs expected ({sorted(seen)})")
    return out


def test_every_pwm_output_is_checked_in_every_scenario():
    problems = [g for ex in sorted(p for p in EXAMPLES.iterdir() if (p / "sim").is_dir()) for g in gaps(ex)]
    assert not problems, "\n".join(problems)


def test_a_scenario_missing_a_pwm_output_is_reported(tmp_path):
    # twin: an LED and a servo, but the scenario only checks the LED
    ex = tmp_path / "two_pwm"
    (ex / "src").mkdir(parents=True)
    (ex / "sim").mkdir()
    (ex / "src" / "app.cpp").write_text("vr::Pwm led{pins::LED, 1000};\nvr::Pwm servo{pins::SERVO, 50};\n")
    steps = [{"expect": {"pwm": {"pin": "GPIO2", "duty": [49, 51]}}}]
    (ex / "sim" / "scenario-esp32.yaml").write_text(yaml.safe_dump({"steps": steps}))
    (ex / "sim" / "scenario-esp32-fail.yaml").write_text(yaml.safe_dump({"steps": []}))
    assert pwm_outputs(ex) == 2
    global EXAMPLES
    saved, EXAMPLES = EXAMPLES, tmp_path
    try:
        found = gaps(ex)
    finally:
        EXAMPLES = saved
    assert found == ["two_pwm/sim/scenario-esp32.yaml: 1 of 2 PWM outputs expected (['GPIO2'])"]
    steps.append({"expect": {"pwm": {"pin": "GPIO18", "duty": [7, 8]}}})
    (ex / "sim" / "scenario-esp32.yaml").write_text(yaml.safe_dump({"steps": steps}))
    assert gaps(ex) == []

