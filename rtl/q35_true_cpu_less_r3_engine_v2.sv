`timescale 1ns/1ps

// Final reviewed R3 engine.  A timeout that occurs before frame_end invalidates
// the in-progress command; only a timeout event coincident with frame_end uses
// timer-first/accepted-command-second priority.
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

    localparam logic [5:0] STATUS_OUTPUT_ENABLED = 6'h01;
    localparam logic [5:0] STATUS_LEASE_ACTIVE   = 6'h02;
    localparam logic [5:0] STATUS_ADC_VALID      = 6'h04;
    localparam logic [5:0] STATUS_COMM_ERROR     = 6'h08;
    localparam logic [5:0] STATUS_LEASE_EXPIRED  = 6'h10;
    localparam logic [5:0] STATUS_PWM_BUSY       = 6'h20;

    logic [6:0] rx_count;
    logic [7:0] rx_shift;
    logic [7:0] rx_crc;
    logic       rx_crc_match;
    logic       rx_structure_ok;
    logic [7:0] staged_sequence;
    logic [1:0] staged_flags;
    logic [7:0] staged_gpio;
    logic [7:0] staged_pwm;

    logic [5:0] tx_status_snapshot;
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
        input logic [5:0] status_value,
        input logic [7:0] gpio_value,
        input logic [7:0] pwm_value,
        input logic [9:0] adc_value
    );
        begin
            case (byte_index)
                3'd0: response_byte = RESPONSE_MAGIC;
                3'd1: response_byte = ack_value;
                3'd2: response_byte = {adc_value[9:8], status_value};
                3'd3: response_byte = gpio_value;
                3'd4: response_byte = pwm_value;
                3'd5: response_byte =
                    (status_value[0] && status_value[1]) ? gpio_value : 8'h00;
                3'd6: response_byte = adc_value[7:0];
                default: response_byte = 8'h00;
            endcase
        end
    endfunction

    logic [5:0] live_status;
    always_comb begin
        live_status = 6'h00;
        if (output_enabled)        live_status |= STATUS_OUTPUT_ENABLED;
        if (lease_active)         live_status |= STATUS_LEASE_ACTIVE;
        if (adc_valid)            live_status |= STATUS_ADC_VALID;
        if (comm_error_sticky)    live_status |= STATUS_COMM_ERROR;
        if (lease_expired_sticky) live_status |= STATUS_LEASE_EXPIRED;
        if (pwm_busy)             live_status |= STATUS_PWM_BUSY;
    end

    wire output_gate = output_enabled && lease_active;
    always_comb begin
        logical_gpio_out = output_gate ? accepted_gpio : 8'h00;
        pwm_duty_out = accepted_pwm;
        pwm_output_gate = output_gate;
    end

    logic [7:0] tx_payload_byte;
    logic       tx_payload_bit;
    always_comb begin
        tx_payload_byte = response_byte(
            rx_count[5:3],
            ack_sequence,
            tx_status_snapshot,
            accepted_gpio,
            accepted_pwm,
            tx_adc_snapshot
        );
        tx_payload_bit = select_msb_bit(tx_payload_byte, rx_count[2:0]);

        if (!frame_active || rx_count >= 7'd64) begin
            miso_bit = 1'b0;
        end else if (rx_count < 7'd56) begin
            miso_bit = response_abort ? 1'b0 : tx_payload_bit;
        end else begin
            miso_bit = response_abort
                ? ~tx_crc[7 - rx_count[2:0]]
                :  tx_crc[7 - rx_count[2:0]];
        end
    end

    wire [7:0] tx_crc_if_sampled = crc8_next_bit(tx_crc, miso_bit);
    wire [7:0] assembled_rx_byte = {rx_shift[6:0], mosi_bit};
    wire [7:0] rx_crc_after_bit = crc8_next_bit(rx_crc, mosi_bit);

    wire sample_now = sample_bit_pulse && frame_active && (rx_count < 7'd65);
    wire [6:0] count_at_frame_end =
        rx_count + ((frame_end_pulse && sample_now) ? 7'd1 : 7'd0);
    wire crc_match_at_frame_end =
        (frame_end_pulse && sample_now && rx_count == 7'd63)
            ? (rx_crc == assembled_rx_byte)
            : rx_crc_match;
    wire wire_valid_at_frame_end =
        (count_at_frame_end == 7'd64) &&
        rx_structure_ok &&
        crc_match_at_frame_end;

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
            rx_shift <= 8'h00;
            rx_crc <= 8'h00;
            rx_crc_match <= 1'b0;
            rx_structure_ok <= 1'b1;
            staged_sequence <= 8'h00;
            staged_flags <= 2'b00;
            staged_gpio <= 8'h00;
            staged_pwm <= 8'h00;
            tx_status_snapshot <= 6'h00;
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
            accepted_pulse <= 1'b0;
            frame_error_pulse <= 1'b0;
            lease_reload_pulse <= 1'b0;
            pwm_update_pulse <= 1'b0;
            pwm_disable_pulse <= 1'b0;
            adc_trigger_pulse <= 1'b0;

            if (lease_timeout_pulse && (output_enabled || lease_active)) begin
                output_enabled <= 1'b0;
                lease_active <= 1'b0;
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
                rx_shift <= 8'h00;
                rx_crc <= 8'h00;
                rx_crc_match <= 1'b0;
                rx_structure_ok <= 1'b1;
                staged_sequence <= 8'h00;
                staged_flags <= 2'b00;
                staged_gpio <= 8'h00;
                staged_pwm <= 8'h00;
                tx_status_snapshot <= live_status;
                tx_adc_snapshot <= adc_result;
                tx_crc <= 8'h00;
            end

            if (sample_now) begin
                rx_shift <= assembled_rx_byte;
                if (rx_count < 7'd56)
                    rx_crc <= rx_crc_after_bit;

                if (rx_count[2:0] == 3'd7 && rx_count < 7'd64) begin
                    case (rx_count[5:3])
                        3'd0: if (assembled_rx_byte != COMMAND_MAGIC)
                                  rx_structure_ok <= 1'b0;
                        3'd1: staged_sequence <= assembled_rx_byte;
                        3'd2: begin
                            staged_flags <= assembled_rx_byte[1:0];
                            if (assembled_rx_byte[7:2] != 6'h00)
                                rx_structure_ok <= 1'b0;
                        end
                        3'd3: staged_gpio <= assembled_rx_byte;
                        3'd4: staged_pwm <= assembled_rx_byte;
                        3'd5: if (assembled_rx_byte != PROTOCOL_VERSION)
                                  rx_structure_ok <= 1'b0;
                        3'd6: if (assembled_rx_byte != 8'h00)
                                  rx_structure_ok <= 1'b0;
                        3'd7: rx_crc_match <= (rx_crc == assembled_rx_byte);
                    endcase
                end

                if (rx_count < 7'd64)
                    rx_count <= rx_count + 7'd1;
                else
                    rx_count <= 7'd65;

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
                        lease_active <= 1'b0;
                        accepted_gpio <= 8'h00;
                        accepted_pwm <= 8'h00;
                        pwm_busy <= 1'b0;
                        pwm_disable_pulse <= 1'b1;
                    end else begin
                        output_enabled <= 1'b1;
                        lease_active <= 1'b1;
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
