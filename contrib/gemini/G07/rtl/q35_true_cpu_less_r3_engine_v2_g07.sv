`timescale 1ns/1ps

// Experimental G07 engine area revision. Same R3 command/response contract:
// 24-bit staging shifts over sequence/GPIO/PWM slots; only the two flag bits
// are stored. A serial fixed-field/CRC checker replaces the byte buffer and
// CRC result latch. During the CRC slot the receiver shifts the expected
// residue out MSB-first. The coincident end/sample case inspects the final
// bit before admitting the frame. The separate count-full bit is sticky until
// start; low bit 0/1 distinguishes a full frame from overflow.
// Enable and lease are the same state: asynchronous reset, lease timeout,
// and accepted enable/disable are their only writers. MISO, timeout and PWM
// priorities remain covered by the reference comparisons.
//
// Generic LUT4/FF screen only; not a physical PIC18F56Q35 CLB fit claim.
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

    localparam logic [7:0] RESPONSE_MAGIC = 8'h5A;

    logic [6:0] rx_count;
    logic [7:0] rx_crc;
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

    assign lease_active = output_enabled;
    wire output_gate = output_enabled;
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

        miso_bit = frame_active && !rx_count[6] && ((tx_in_crc && (response_abort ^ tx_crc[7])) || (!response_abort && tx_payload_bit));
    end

    // Gating feedback to 0 during byte 7 turns the CRC shift register into a
    // pure MSB-first serializer, removing the 8:1 TX CRC output MUX.
    wire       tx_crc_fb = !tx_in_crc && (tx_crc[7] ^ miso_bit);
    wire [7:0] tx_crc_next = {tx_crc[6:0], 1'b0} ^ (tx_crc_fb ? 8'h07 : 8'h00);
    wire [7:0] rx_crc_after_bit = {rx_crc[6:0],1'b0} ^ ((rx_crc[7] ^ mosi_bit) && !tx_in_crc ? 8'h07 : 8'h00);

    wire sample_now = sample_bit_pulse && frame_active && !(rx_count[6] && rx_count[0]);
    wire final_sample = sample_now && (rx_count == 7'd63);
    wire fixed_check_en = byte_idx==0 || (byte_idx==2 && bit_idx<6) || byte_idx==5 || byte_idx==6;
    wire expected_rx_bit = ((byte_idx==0) && !(bit_idx[0]^bit_idx[2])) || ((byte_idx==5) && (bit_idx==6));
    wire rx_bad = (mosi_bit != (tx_in_crc ? rx_crc[7] : expected_rx_bit));
    wire wire_valid_at_frame_end =
        rx_structure_ok && ((rx_count[6] && !(rx_count[0] || sample_now)) || (final_sample && !rx_bad));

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
            rx_crc <= 8'h00;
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
                pwm_busy <= 1'b0;
                lease_expired_sticky <= 1'b1;
                if (frame_active && !frame_end_pulse)
                    response_abort <= 1'b1;
            end

            if (timeout_active || commit_valid) begin
                output_enabled <= commit_enable;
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
                    rx_structure_ok <= 1'b1;
                staged_pwm_diff <= 1'b0;
                tx_adc_valid_snap <= adc_valid;
                tx_pwm_busy_snap <= pwm_busy;
                tx_adc_snapshot <= adc_result;
                tx_crc <= 8'h00;
            end

            if (sample_now) begin
                if (!rx_count[6]) begin
                    tx_crc <= tx_crc_next;
                    rx_crc <= rx_crc_after_bit;
                    if (rx_bad && (fixed_check_en || tx_in_crc))
                        rx_structure_ok <= 1'b0;
                    if (byte_idx == 3'd4 && (mosi_bit != bit4))
                        staged_pwm_diff <= 1'b1;
                    if (byte_idx == 3'd1 || byte_idx == 3'd3 || byte_idx == 3'd4)
                        {staged_sequence,staged_gpio,staged_pwm} <=
                            {staged_sequence[6:0],staged_gpio,staged_pwm,mosi_bit};
                    if (byte_idx == 3'd2 && bit_idx[2:1]==3)
                        staged_flags <= {staged_flags[0],mosi_bit};
                end
                rx_count[5:0] <= rx_count[5:0] + 6'd1;
                if (&rx_count[5:0]) rx_count[6] <= 1'b1;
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
                        pwm_busy <= 1'b0;
                    end else begin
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
