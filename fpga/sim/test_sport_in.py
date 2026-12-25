"""cocotb test of rtl/sport_in.sv: frames sent bit by bit as
rtl/sport_out.sv sends them (and as the SHARC's SPORT2A does), count from
0 to 255 at MCLK; each frame's two words come back whole, together.

A frame is slot 0 (FRM low, counts 128 .. 255) and then slot 1 (FRM
high, counts 0 .. 127 of the next round), as I2S's left then right: the
SHARC's I then Q of one sample. Frame f here is slot 0 in round f and
slot 1 in round f + 1. (Before 2026-12-24 this test sent slot 1 first and
so passed a sport_in.sv that paired each I with the previous frame's Q.)"""
import random

import cocotb
from cocotb.clock import Clock
from cocotb.triggers import FallingEdge, RisingEdge, ReadOnly


@cocotb.test()
async def frames_come_back(dut):
    rnd = random.Random(3)
    frames = [(rnd.getrandbits(32), rnd.getrandbits(32)) for _ in range(6)]

    def frame(f):
        return frames[f] if 0 <= f < len(frames) else (0, 0)

    cocotb.start_soon(Clock(dut.clk, 81.4, unit="ns").start())
    dut.sd.value = 0
    dut.count.value = 0
    got = []
    sd = 0
    for n in range(256 * (len(frames) + 2)):
        count = n % 256
        r = n // 256
        await FallingEdge(dut.clk)
        dut.count.value = count
        dut.sd.value = sd
        await RisingEdge(dut.clk)
        # as sport_out.sv: at count[1:0] = 11 the line takes the next bit,
        # slot 0's in the second half of a round, slot 1's (the frame begun
        # in the round before) in the first
        if count & 3 == 3:
            bit = 31 - ((count >> 2) & 31)
            sd = (frame(r)[0] if count & 128 else frame(r - 1)[1]) >> bit & 1
        await ReadOnly()
        if int(dut.got.value):
            got.append((int(dut.slot0.value), int(dut.slot1.value)))
    # one "got" a round; the first (round 0) holds no whole frame, then
    # round k + 1 gives frame k
    assert got[1:1 + len(frames)] == frames, (got[:4], frames[:3])
