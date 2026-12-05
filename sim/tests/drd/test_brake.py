import pytest
from api import Board


def accel(frame) -> int:
    return frame.data[0] | (frame.data[1] << 8)


def motor_frames_after(board: Board, t_ms: float):
    return [f for f in board.can.sent(0x401) if f.time_ms > t_ms]


def press_brake(board: Board, pressed: bool):
    board.gpio.set("C", 9, pressed)


def drive_forward_with_throttle(board: Board):
    """Boot, shift PARK -> FORWARD (needs brake held + low speed), release brake, apply throttle."""
    board.gpio.set("A", 10, True)  # button idle (pull-up)
    board.adc.set(1, channel=8, raw=3000)
    board.adc.set(2, channel=9, raw=3000)
    board.wait(500)  # boot

    press_brake(board, True)
    board.wait(50)
    board.gpio.set("A", 10, False)  # press NEXT
    board.wait(50)
    board.gpio.set("A", 10, True)
    press_brake(board, False)
    board.wait(100)

    last = board.can.sent(0x401)[-1]
    assert accel(last) > 0, f"Setup failed: not driving forward with throttle (last frame {last})"


@pytest.mark.xfail(
    reason="Need to double check the polarity of the interrupt",
    strict=False,
)
def test_brake_press_zeroes_accel_fast(board: Board):
    """1. Brake press -> accel 0 on the bus within 2 ms (the poll alone could take up to 25 ms)."""
    drive_forward_with_throttle(board)

    t_press = board.time_ms
    press_brake(board, True)
    board.wait(30)

    zero = [f for f in motor_frames_after(board, t_press) if accel(f) == 0]
    assert zero, "No accel-0 frame after brake press"
    latency = zero[0].time_ms - t_press
    assert latency <= 2, f"Brake -> accel 0 took {latency:.2f} ms (expected <= 2 ms via ISR wake)"


def test_held_brake_keeps_accel_zero(board: Board):
    """2. Brake + full throttle held for 1 s -> every motor frame has accel 0."""
    drive_forward_with_throttle(board)

    press_brake(board, True)
    board.wait(30)  # let the first brake cycle land
    t_start = board.time_ms
    board.wait(1000)

    frames = motor_frames_after(board, t_start)
    assert len(frames) >= 35, f"Only {len(frames)} motor frames in 1 s"
    bad = [(round(f.time_ms, 1), accel(f)) for f in frames if accel(f) != 0]
    assert not bad, f"Throttle leaked through while braking: {bad[:5]}"


def test_brake_release_resumes_throttle(board: Board):
    """3. Brake release -> throttle back within one FSM period."""
    drive_forward_with_throttle(board)

    press_brake(board, True)
    board.wait(200)
    t_release = board.time_ms
    press_brake(board, False)
    board.wait(50)

    resumed = [f for f in motor_frames_after(board, t_release) if accel(f) > 0]
    assert resumed, "Throttle never came back after brake release"
    latency = resumed[0].time_ms - t_release
    print(f"\nbrake release -> throttle: {latency:.2f} ms")
    assert latency <= 27, f"Throttle resumed after {latency:.1f} ms"


def test_brake_noise_does_not_starve_other_messages(board: Board):
    """4. 500 Hz noise on the brake line for 1 s -> board stays healthy, other traffic on time."""
    board.wait(500)  # boot
    t_start = board.time_ms

    edges = 0
    for _ in range(500):  # 1 s of 500 Hz square wave
        press_brake(board, True)
        board.wait(1)
        press_brake(board, False)
        board.wait(1)
        edges += 1
    board.wait(200)

    assert board.symbol_at_pc() not in ("Error_Handler", "HardFault_Handler")

    diag = [f.time_ms for f in board.can.sent(0x403) if f.time_ms > t_start]
    gaps = [b - a for a, b in zip(diag, diag[1:])]
    assert len(gaps) >= 9 and all(90 <= g <= 115 for g in gaps), f"Diagnostic gaps: {gaps}"

    req = [f.time_ms for f in board.can.sent(0x08F89540) if f.time_ms > t_start]
    req_gaps = [b - a for a, b in zip(req, req[1:])]
    assert req_gaps and min(req_gaps) >= 99, f"Mitsuba request faster than 100 ms: {req_gaps}"

    # No amplification: at most one motor frame per brake edge plus the normal 25 ms ticks.
    motor = motor_frames_after(board, t_start)
    window_ms = board.time_ms - t_start
    limit = edges + window_ms / 27
    assert len(motor) <= limit, f"{len(motor)} motor frames for {edges} brake edges (limit {limit:.0f})"
    print(f"\nmotor frames during noise: {len(motor)} for {edges} falling edges in {window_ms:.0f} ms")
