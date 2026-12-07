`timescale 1ns/1ps

// Final reviewed R3 engine (area-optimized bit-serial realization).
// A timeout that occurs before frame_end invalidates the in-progress command;
// only a timeout event coincident with frame_end uses timer-first /
// accepted-command-second priority.
module q35_true_cpu_less_r3_engine_v2 (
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
    logic [7:0] rx_crc;
    logic       rx_structure_ok;
    logic [7:0] staged_sequence;
    logic [1:0] staged_flags;
    logic [7:0] staged_gpio;
    logic [7:0] staged_pwm;

    // output_enabled and lease_active are structurally identical in every
    // reachable state; compress the status snapshot to 5 bits.
    logic [4:0] tx_status_snapshot;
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

    function automatic logic select_msb_bit(
        input logic [7:0] value,
        input logic [2:0] bit_index
    );
        begin
            select_msb_bit = value[7 - bit_index];
        end
    endfunction

    function automatic logic [7:0] response_byte(
        input logic [2:0] byte_index,
        input logic [7:0] ack_value,
        input logic [4:0] status_value,
        input logic [7:0] gpio_value,
        input logic [7:0] pwm_value,
        input logic [9:0] adc_value,
        input logic [7:0] crc_value
    );
        begin
            case (byte_index)
                3'd0: response_byte = RESPONSE_MAGIC;
                3'd1: response_byte = ack_value;
                3'd2: response_byte = {
                    adc_value[9:8],
                    status_value[4:1],
                    status_value[0],
                    status_value[0]
                };
                // accepted_gpio is always 8'h00 whenever output_enabled==0,
                // so response byte 5 (logical output image) equals byte 3.
                3'd3, 3'd5: response_byte = gpio_value;
                3'd4: response_byte = pwm_value;
                3'd6: response_byte = adc_value[7:0];
                default: response_byte = crc_value;
            endcase
        end
    endfunction

    // Invariant: accepted_gpio is cleared whenever output_enabled clears,
    // and lease_active tracks output_enabled identically on every edge.
    always_comb begin
        lease_active = output_enabled;
        logical_gpio_out = accepted_gpio;
        pwm_duty_out = accepted_pwm;
        pwm_output_gate = output_enabled;
    end

    wire tx_in_crc = (rx_count[5:3] == 3'd7);
    logic [7:0] tx_payload_byte;
    logic       tx_payload_bit;
    always_comb begin
        tx_payload_byte = response_byte(
            rx_count[5:3],
            ack_sequence,
            tx_status_snapshot,
            accepted_gpio,
            accepted_pwm,
            tx_adc_snapshot,
            tx_crc
        );
        tx_payload_bit = select_msb_bit(tx_payload_byte, rx_count[2:0]);

        if (!frame_active || rx_count[6]) begin
            miso_bit = 1'b0;
        end else if (tx_in_crc) begin
            miso_bit = response_abort ? ~tx_payload_bit : tx_payload_bit;
        end else begin
            miso_bit = response_abort ? 1'b0 : tx_payload_bit;
        end
    end

    wire [7:0] tx_crc_if_sampled = crc8_next_bit(tx_crc, miso_bit);
    wire [7:0] rx_crc_after_bit = crc8_next_bit(rx_crc, mosi_bit);

    wire sample_now = sample_bit_pulse && frame_active && !(rx_count[6] && rx_count[0]);
    wire bit63_coincident = frame_end_pulse && sample_now && (rx_count == 7'd63);
    wire exact_64_at_frame_end =
        (frame_end_pulse && sample_now) ? (rx_count == 7'd63) : (rx_count == 7'd64);

    // CRC-8/ATM (poly=0x07, init=0, xorout=0): feeding all 64 bits yields a
    // zero residual iff the final byte equals the CRC of bytes 0..6.
    wire rx_crc_match =
        (rx_crc[6:0] == 7'd0) &&
        (rx_crc[7] == (bit63_coincident ? mosi_bit : 1'b0));
    wire wire_valid_at_frame_end =
        exact_64_at_frame_end &&
        rx_structure_ok &&
        rx_crc_match;

    wire effective_output_enabled = output_enabled && !lease_timeout_pulse;
    wire effective_pwm_busy = pwm_busy && !pwm_apply_done_pulse;
    wire requested_enable = staged_flags[0];
    wire requested_clear = staged_flags[1];
    wire requested_pwm_change = staged_pwm != accepted_pwm;
    wire reject_for_pwm_busy =
        wire_valid_at_frame_end &&
        requested_enable &&
        effective_output_enabled &&
        effective_pwm_busy &&
        requested_pwm_change;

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
            tx_status_snapshot <= 5'h00;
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
            accepted_pulse <= 1'b0;
            frame_error_pulse <= 1'b0;
            lease_reload_pulse <= 1'b0;
            pwm_update_pulse <= 1'b0;
            pwm_disable_pulse <= 1'b0;
            adc_trigger_pulse <= 1'b0;

            if (lease_timeout_pulse && output_enabled) begin
                output_enabled <= 1'b0;
                accepted_gpio <= 8'h00;
                accepted_pwm <= 8'h00;
                pwm_busy <= 1'b0;
                lease_expired_sticky <= 1'b1;
                pwm_disable_pulse <= 1'b1;
                // Nonblocking semantics intentionally leave response_abort=0
                // for a timeout that is exactly coincident with frame_end.
                if (frame_active && !frame_end_pulse)
                    response_abort <= 1'b1;
            end

            if (pwm_apply_done_pulse)
                pwm_busy <= 1'b0;

            if (frame_start_pulse) begin
                frame_active <= 1'b1;
                response_abort <= 1'b0;
                rx_count <= 7'd0;
                rx_crc <= 8'h00;
                rx_structure_ok <= 1'b1;
                tx_status_snapshot <= {
                    pwm_busy,
                    lease_expired_sticky,
                    comm_error_sticky,
                    adc_valid,
                    output_enabled
                };
                tx_adc_snapshot <= adc_result;
                tx_crc <= 8'h00;
            end

            if (sample_now) begin
                if (!rx_count[6]) begin
                    rx_crc <= rx_crc_after_bit;
                    case (rx_count[5:3])
                        3'd0: if (mosi_bit != select_msb_bit(COMMAND_MAGIC, rx_count[2:0]))
                                  rx_structure_ok <= 1'b0;
                        3'd1: staged_sequence <= {staged_sequence[6:0], mosi_bit};
                        3'd2: begin
                            if (rx_count[2:1] != 2'b11) begin
                                if (mosi_bit != 1'b0)
                                    rx_structure_ok <= 1'b0;
                            end else begin
                                staged_flags <= {staged_flags[0], mosi_bit};
                            end
                        end
                        3'd3: staged_gpio <= {staged_gpio[6:0], mosi_bit};
                        3'd4: staged_pwm <= {staged_pwm[6:0], mosi_bit};
                        3'd5: if (mosi_bit != select_msb_bit(PROTOCOL_VERSION, rx_count[2:0]))
                                  rx_structure_ok <= 1'b0;
                        3'd6: if (mosi_bit != 1'b0)
                                  rx_structure_ok <= 1'b0;
                        default: begin end
                    endcase
                end

                rx_count <= rx_count + 7'd1;

                if (rx_count < 7'd56)
                    tx_crc <= tx_crc_if_sampled;
            end

            if (frame_end_pulse) begin
                frame_active <= 1'b0;
                adc_trigger_pulse <= 1'b1;

                if (response_abort) begin
                    // A timeout before this boundary invalidated the command.
                    // LEASE_EXPIRED, not COMM_ERROR, is the diagnostic authority.
                end else if (!wire_valid_at_frame_end) begin
                    comm_error_sticky <= 1'b1;
                    frame_error_pulse <= 1'b1;
                end else if (reject_for_pwm_busy) begin
                    // No accepted-state, ACK, sticky-clear or lease side effect.
                end else begin
                    if (requested_clear) begin
                        comm_error_sticky <= 1'b0;
                        lease_expired_sticky <= 1'b0;
                    end

                    ack_sequence <= staged_sequence;
                    accepted_pulse <= 1'b1;

                    if (!requested_enable) begin
                        output_enabled <= 1'b0;
                        accepted_gpio <= 8'h00;
                        accepted_pwm <= 8'h00;
                        pwm_busy <= 1'b0;
                        pwm_disable_pulse <= 1'b1;
                    end else begin
                        output_enabled <= 1'b1;
                        accepted_gpio <= staged_gpio;
                        accepted_pwm <= staged_pwm;
                        lease_reload_pulse <= 1'b1;

                        if (!effective_output_enabled) begin
                            pwm_busy <= 1'b0;
                            pwm_update_pulse <= 1'b1;
                        end else if (staged_pwm != accepted_pwm) begin
                            pwm_busy <= 1'b1;
                            pwm_update_pulse <= 1'b1;
                        end else begin
                            pwm_busy <= effective_pwm_busy;
                        end
                    end
                end
            end
        end
    end

endmodule
