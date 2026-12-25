// One serial data line from a SHARC SPORT, the mirror of sport_out.sv:
// the transmit IF the SHARC sends on SPORT2A (DFX_TXIF), in the format
// our SHARC program sets its transmitters to (src/dsp/board.c, 32-bit
// I2S, our BCLK and FRM): two 32-bit slots a frame, MSB first, one BCLK
// after FRM changes, slot 0 while FRM is low, slot 1 while it is high.
// The SHARC changes the line as BCLK falls; it is taken as BCLK rises.
//
// count is audio_clocks.sv's: BCLK is count[1], FRM is ~count[7]. The
// line goes through one flip-flop first (it comes from the SHARC's clock
// domain), then a bit is taken at count[1:0] = 10, where BCLK has just
// risen in the delayed copy: BCLK k's bit (k = count[7:2]) at count 4k + 2.
//
// A frame is slot 0 (FRM low, count 128 .. 255) and then slot 1 (FRM high,
// count 0 .. 127 of the next round), as sport_out.sv sends it: I2S's left
// then right, the SHARC's I then Q of one sample. With the one-bit delay
// slot 0's bits are taken at counts 134 .. 254 and 2, slot 1's at 6 ..
// 130. So at count 131 the register holds one frame, slot 0 then slot 1:
// both are taken there, and got pulses for one clock.
//
// (Until 2026-12-24 they were taken at count 3, where the register holds
// slot 1 and then the NEXT frame's slot 0: each I went out with the
// previous sample's Q, a 1/48 kHz skew between I and Q that left the
// opposite sideband only ~14-20 dB down in SSB. Found by Bruce W1BAW,
// Open705 issue #75.)
`default_nettype none

module sport_in (
    input  logic        clk,            // MCLK
    input  logic [7:0]  count,          // audio_clocks.sv's
    input  logic        sd,             // the data line
    output logic [31:0] slot0 = '0,
    output logic [31:0] slot1 = '0,
    output logic        got = 1'b0
);
    logic        sd1 = 1'b0;
    logic [63:0] sr = '0;

    always_ff @(posedge clk) begin
        sd1 <= sd;
        got <= 1'b0;
        if (count[1:0] == 2'b10)
            sr <= {sr[62:0], sd1};
        if (count == 8'd131) begin
            slot0 <= sr[63:32];         // I, the older half
            slot1 <= sr[31:0];          // Q
            got   <= 1'b1;
        end
    end
endmodule

`default_nettype wire
