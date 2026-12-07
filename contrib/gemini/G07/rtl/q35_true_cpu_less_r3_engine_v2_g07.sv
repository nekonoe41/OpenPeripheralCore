`timescale 1ns/1ps

// G07 isolated area-screened realization of the Q35 true CPU-less R3 engine.
// Base SHA: 6b85fc881be6e0ef342c7c45079e2e3eb599ad07
//
// Design rule (strict non-overlap with Draft PR #1 @ 1cb1091f5d308b532c8bfa0c5b39dc091cf4ac4a):
//   PR #1 already applies: (1) bit-serial RX removing rx_shift, (2) residual-zero
//   CRC-8 removing rx_crc_match, (3) merging lease_active into output_enabled and
//   compressing tx_status_snapshot to 5 bits with shared byte 3/5 and logical_gpio_out,
//   and (4) folding tx_crc into the shared response_byte MUX.
//
//   G07 intentionally retains the base byte-assembled RX path (rx_shift), explicit
//   rx_crc_match FF, and independent lease_active FF, and introduces five orthogonal
//   area reductions while preserving 100% of response bytes, CRC-8/ATM, and cycle timing:
//     G07-1: Volatile-only status snapshot (2 FF: adc_valid, pwm_busy; invariant bits read live)
//     G07-2: Bit-first TX MUX + feedback-zero tx_crc shift-out during byte 7
//     G07-3: Shared single 8-bit RX/CRC equality comparator across bytes 0, 2, 5, 6, and 7
//     G07-4: 1-bit incremental PWM-change detector reusing TX bit4 during byte 4
//     G07-5: 3-stage byte-serial staging chain (staged_sequence <- staged_gpio <- staged_pwm)
//            and explicit DFFE-friendly output commit/clear factoring.
//
// NOTE: Generic Yosys 4-LUT / FF / BLE lower-bound screening only.
//       Official Microchip CLB Synthesizer fit remains BLOCKED_UNTIL_EXACT_CLB_DEVICE_IMAGE.
module q35_true_cpu_less_r3_engine_v2_g07 (
    input  logic       clk,
    input  logic       reset_n,
    input  logic       frame_start_pulse,
    input  logic       sample_bit_pulse,
    input  logic       frame_end_pulse,
    input  logic       mosi_bit,
    input  logic       lease_timeout_pulse,
    input  logic       pwm_apply_done_pulse,
    input  logic [9:0] adc_result,
    input  logic       adc_valid,

    output logic       miso_bit,
    output logic       frame_active,
    output logic       accepted_pulse,
    output logic       frame_error_pulse,
    output logic       lease_reload_pulse,
    output logic       pwm_update_pulse,
    output logic       pwm_disable_pulse,
    output logic       adc_trigger_pulse,
    output logic       response_abort,

    output logic [7:0] ack_sequence,
    output logic [7:0] accepted_gpio,
    output logic [7:0] accepted_pwm,
    output logic [7:0] logical_gpio_out,
    output logic [7:0] pwm_duty_out,
    output logic       pwm_output_gate,
    output logic       output_enabled,
    output logic       lease_active,
    output logic       comm_error_sticky,
    output logic       lease_expired_sticky,
    output logic       pwm_busy
);

    localparam logic [7:0] COMMAND_MAGIC = 8'hA5;
    localparam logic [7:0] RESPONSE_MAGIC = 8'h5A;
    localparam logic [7:0] PROTOCOL_VERSION = 8'h02;

    logic [6:0] rx_count;
    logic [6:0] rx_shift;
    logic [7:0] rx_crc;
    logic       rx_crc_match;
    logic       rx_structure_ok;
    logic [7:0] staged_sequence;
    logic [1:0] staged_flags;
    logic [7:0] staged_gpio;
    logic [7:0] staged_pwm;
    logic       staged_pwm_diff;

    // G07-1: Snapshot only status bits that can change mid-frame without aborting
    // the response (adc_valid and pwm_busy). Non-volatile status bits
    // (output_enabled, lease_active, comm_error_sticky, lease_expired_sticky)
    // remain invariant throughout any non-aborted frame and are read live.
    logic       tx_adc_valid_snap;
    logic       tx_pwm_busy_snap;
    logic [9:0] tx_adc_snapshot;
    logic [7:0] tx_crc;

    function automatic logic [7:0] crc8_next_bit(
        input logic [7:0] state,
        input logic       data_bit
    );
        logic feedback;
        begin
            feedback = state[7] ^ data_bit;
            crc8_next_bit = {state[6:0], 1'b0};
            if (feedback)
                crc8_next_bit = crc8_next_bit ^ 8'h07;
        end
    endfunction

    wire output_gate = output_enabled && lease_active;
    always_comb begin
        logical_gpio_out = output_gate ? accepted_gpio : 8'h00;
        pwm_duty_out = accepted_pwm;
        pwm_output_gate = output_gate;
    end

    // G07-2: Bit-first TX MUX + feedback-zero tx_crc shift-out in byte 7.
    wire [2:0] bit_idx = rx_count[2:0];
    wire [2:0] byte_idx = rx_count[5:3];
    wire       tx_in_crc = (byte_idx == 3'd7);

    wire [7:0] tx_byte2 = {
        tx_adc_snapshot[9:8],
        tx_pwm_busy_snap,
        lease_expired_sticky,
        comm_error_sticky,
        tx_adc_valid_snap,
        lease_active,
        output_enabled
    };
    wire [7:0] tx_byte6 = tx_adc_snapshot[7:0];

    wire bit0 = RESPONSE_MAGIC[7 - bit_idx];
    wire bit1 = ack_sequence[7 - bit_idx];
    wire bit2 = tx_byte2[7 - bit_idx];
    wire bit3 = accepted_gpio[7 - bit_idx];
    wire bit4 = accepted_pwm[7 - bit_idx];
    wire bit5 = output_gate ? bit3 : 1'b0;
    wire bit6 = tx_byte6[7 - bit_idx];

    logic tx_payload_bit;
    always_comb begin
        case (byte_idx)
            3'd0:    tx_payload_bit = bit0;
            3'd1:    tx_payload_bit = bit1;
            3'd2:    tx_payload_bit = bit2;
            3'd3:    tx_payload_bit = bit3;
            3'd4:    tx_payload_bit = bit4;
            3'd5:    tx_payload_bit = bit5;
            3'd6:    tx_payload_bit = bit6;
            default: tx_payload_bit = 1'b0;
        endcase

        if (!frame_active || rx_count[6]) begin
            miso_bit = 1'b0;
        end else if (tx_in_crc) begin
            miso_bit = response_abort ? ~tx_crc[7] : tx_crc[7];
        end else begin
            miso_bit = response_abort ? 1'b0 : tx_payload_bit;
        end
    end

    // Gating feedback to 0 during byte 7 turns the CRC shift register into a
    // pure MSB-first serializer, removing the 8:1 TX CRC output MUX.
    wire       tx_crc_fb = !tx_in_crc && (tx_crc[7] ^ miso_bit);
    wire [7:0] tx_crc_next = {tx_crc[6:0], 1'b0} ^ (tx_crc_fb ? 8'h07 : 8'h00);
    wire [7:0] assembled_rx_byte = {rx_shift[6:0], mosi_bit};
    wire [7:0] rx_crc_after_bit = crc8_next_bit(rx_crc, mosi_bit);

    // G07-3: Shared single 8-bit comparator across bytes 0, 2, 5, 6, and 7 (CRC).
    logic [7:0] expected_rx_byte;
    always_comb begin
        case (byte_idx)
            3'd0:    expected_rx_byte = COMMAND_MAGIC;
            3'd2:    expected_rx_byte = {6'h00, assembled_rx_byte[1:0]};
            3'd5:    expected_rx_byte = PROTOCOL_VERSION;
            3'd6:    expected_rx_byte = 8'h00;
            default: expected_rx_byte = rx_crc;
        endcase
    end
    wire rx_byte_eq = (assembled_rx_byte == expected_rx_byte);
    wire rx_byte_check_en = (byte_idx == 3'd0) || (byte_idx == 3'd2) ||
                            (byte_idx == 3'd5) || (byte_idx == 3'd6);

    wire sample_now = sample_bit_pulse && frame_active && !(rx_count[6] && rx_count[0]);
    wire [6:0] count_at_frame_end =
        rx_count + ((frame_end_pulse && sample_now) ? 7'd1 : 7'd0);
    wire crc_match_at_frame_end =
        (frame_end_pulse && sample_now && rx_count == 7'd63)
            ? rx_byte_eq
            : rx_crc_match;
    wire wire_valid_at_frame_end =
        (count_at_frame_end == 7'd64) &&
        rx_structure_ok &&
        crc_match_at_frame_end;

    wire effective_output_enabled = output_enabled && !lease_timeout_pulse;
    wire effective_pwm_busy = pwm_busy && !pwm_apply_done_pulse;
    wire requested_enable = staged_flags[0];
    wire requested_clear = staged_flags[1];
    // G07-4: 1-bit incremental PWM change detector reusing TX bit4 in byte 4.
    wire requested_pwm_change = staged_pwm_diff;
    wire reject_for_pwm_busy =
        wire_valid_at_frame_end &&
        requested_enable &&
        effective_output_enabled &&
        effective_pwm_busy &&
        requested_pwm_change;

    // G07-5: Factored control wires for clean DFFE inference on output registers.
    wire timeout_active = lease_timeout_pulse && (output_enabled || lease_active);
    wire commit_valid = frame_end_pulse && !response_abort &&
                        wire_valid_at_frame_end && !reject_for_pwm_busy;
    wire commit_enable = commit_valid && requested_enable;
    wire commit_disable = commit_valid && !requested_enable;

    always_ff @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            frame_active <= 1'b0;
            response_abort <= 1'b0;
            rx_count <= 7'd0;
            rx_shift <= 7'h00;
            rx_crc <= 8'h00;
            rx_crc_match <= 1'b0;
            rx_structure_ok <= 1'b1;
            staged_sequence <= 8'h00;
            staged_flags <= 2'b00;
            staged_gpio <= 8'h00;
            staged_pwm <= 8'h00;
            staged_pwm_diff <= 1'b0;
            tx_adc_valid_snap <= 1'b0;
            tx_pwm_busy_snap <= 1'b0;
            tx_adc_snapshot <= 10'h000;
            tx_crc <= 8'h00;
            ack_sequence <= 8'hFF;
            accepted_gpio <= 8'h00;
            accepted_pwm <= 8'h00;
            output_enabled <= 1'b0;
            lease_active <= 1'b0;
            comm_error_sticky <= 1'b0;
            lease_expired_sticky <= 1'b0;
            pwm_busy <= 1'b0;
            accepted_pulse <= 1'b0;
            frame_error_pulse <= 1'b0;
            lease_reload_pulse <= 1'b0;
            pwm_update_pulse <= 1'b0;
            pwm_disable_pulse <= 1'b0;
            adc_trigger_pulse <= 1'b0;
        end else begin
            accepted_pulse <= commit_valid;
            frame_error_pulse <= frame_end_pulse && !response_abort && !wire_valid_at_frame_end;
            lease_reload_pulse <= commit_enable;
            pwm_update_pulse <= commit_enable && (!effective_output_enabled || requested_pwm_change);
            pwm_disable_pulse <= timeout_active || commit_disable;
            adc_trigger_pulse <= frame_end_pulse;

            if (timeout_active) begin
                output_enabled <= 1'b0;
                lease_active <= 1'b0;
                pwm_busy <= 1'b0;
                lease_expired_sticky <= 1'b1;
                if (frame_active && !frame_end_pulse)
                    response_abort <= 1'b1;
            end

            if (timeout_active || commit_valid) begin
                accepted_gpio <= commit_enable ? staged_gpio : 8'h00;
                accepted_pwm  <= commit_enable ? staged_pwm  : 8'h00;
            end

            if (pwm_apply_done_pulse)
                pwm_busy <= 1'b0;

            if (frame_start_pulse) begin
                frame_active <= 1'b1;
                response_abort <= 1'b0;
                rx_count <= 7'd0;
                rx_crc <= 8'h00;
                rx_crc_match <= 1'b0;
                rx_structure_ok <= 1'b1;
                staged_pwm_diff <= 1'b0;
                tx_adc_valid_snap <= adc_valid;
                tx_pwm_busy_snap <= pwm_busy;
                tx_adc_snapshot <= adc_result;
                tx_crc <= 8'h00;
            end

            if (sample_now) begin
                rx_shift <= assembled_rx_byte[6:0];
                if (!rx_count[6]) begin
                    tx_crc <= tx_crc_next;
                    if (!tx_in_crc)
                        rx_crc <= rx_crc_after_bit;
                    if (byte_idx == 3'd4 && (mosi_bit != bit4))
                        staged_pwm_diff <= 1'b1;
                    if (bit_idx == 3'd7) begin
                        if (rx_byte_check_en && !rx_byte_eq)
                            rx_structure_ok <= 1'b0;
                        if (tx_in_crc)
                            rx_crc_match <= rx_byte_eq;
                        // G07-5: 3-stage byte-serial staging chain with single enable.
                        // Bytes 1, 3, 4 shift in sequence -> gpio -> pwm deterministically
                        // before any valid 64-bit commit, so frame-start clear is unneeded.
                        if (byte_idx == 3'd1 || byte_idx == 3'd3 || byte_idx == 3'd4) begin
                            staged_sequence <= staged_gpio;
                            staged_gpio <= staged_pwm;
                            staged_pwm <= assembled_rx_byte;
                        end
                        if (byte_idx == 3'd2)
                            staged_flags <= assembled_rx_byte[1:0];
                    end
                end
                rx_count <= rx_count + 7'd1;
            end

            if (frame_end_pulse) begin
                frame_active <= 1'b0;
                if (!response_abort && !wire_valid_at_frame_end) begin
                    comm_error_sticky <= 1'b1;
                end else if (commit_valid) begin
                    if (requested_clear) begin
                        comm_error_sticky <= 1'b0;
                        lease_expired_sticky <= 1'b0;
                    end
                    ack_sequence <= staged_sequence;
                    if (commit_disable) begin
                        output_enabled <= 1'b0;
                        lease_active <= 1'b0;
                        pwm_busy <= 1'b0;
                    end else begin
                        output_enabled <= 1'b1;
                        lease_active <= 1'b1;
                        if (!effective_output_enabled)
                            pwm_busy <= 1'b0;
                        else if (requested_pwm_change)
                            pwm_busy <= 1'b1;
                        else
                            pwm_busy <= effective_pwm_busy;
                    end
                end
            end
        end
    end

endmodule
