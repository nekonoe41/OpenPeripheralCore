`timescale 1ns/1ps

// G07 isolated top wrapper binding the unmodified SPI frontend to the G07 engine.
module q35_true_cpu_less_r3_top_v2_g07 (
    input  logic       clk,
    input  logic       reset_n,
    input  logic       ss_n,
    input  logic       sck,
    input  logic       mosi,
    output logic       miso,
    input  logic       lease_timeout,
    input  logic       pwm_apply_done,
    input  logic [9:0] adc_result_in,
    input  logic       adc_valid_in,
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

    logic frame_start_event;
    logic sample_bit_event;
    logic frame_end_event;
    logic mosi_event_bit;
    logic timeout_event;
    logic pwm_done_event;
    logic [9:0] adc_event_result;
    logic adc_event_valid;
    logic frame_active;

    q35_true_cpu_less_r3_spi_frontend frontend (
        .clk(clk),
        .reset_n(reset_n),
        .ss_n_async(ss_n),
        .sck_async(sck),
        .mosi_async(mosi),
        .lease_timeout_async(lease_timeout),
        .pwm_apply_done_async(pwm_apply_done),
        .adc_result_async(adc_result_in),
        .adc_valid_async(adc_valid_in),
        .frame_start_pulse(frame_start_event),
        .sample_bit_pulse(sample_bit_event),
        .frame_end_pulse(frame_end_event),
        .mosi_bit(mosi_event_bit),
        .lease_timeout_pulse(timeout_event),
        .pwm_apply_done_pulse(pwm_done_event),
        .adc_result(adc_event_result),
        .adc_valid(adc_event_valid)
    );

    q35_true_cpu_less_r3_engine_v2_g07 engine (
        .clk(clk),
        .reset_n(reset_n),
        .frame_start_pulse(frame_start_event),
        .sample_bit_pulse(sample_bit_event),
        .frame_end_pulse(frame_end_event),
        .mosi_bit(mosi_event_bit),
        .lease_timeout_pulse(timeout_event),
        .pwm_apply_done_pulse(pwm_done_event),
        .adc_result(adc_event_result),
        .adc_valid(adc_event_valid),
        .miso_bit(miso),
        .frame_active(frame_active),
        .accepted_pulse(accepted_pulse),
        .frame_error_pulse(frame_error_pulse),
        .lease_reload_pulse(lease_reload_pulse),
        .pwm_update_pulse(pwm_update_pulse),
        .pwm_disable_pulse(pwm_disable_pulse),
        .adc_trigger_pulse(adc_trigger_pulse),
        .response_abort(response_abort),
        .ack_sequence(ack_sequence),
        .accepted_gpio(accepted_gpio),
        .accepted_pwm(accepted_pwm),
        .logical_gpio_out(logical_gpio_out),
        .pwm_duty_out(pwm_duty_out),
        .pwm_output_gate(pwm_output_gate),
        .output_enabled(output_enabled),
        .lease_active(lease_active),
        .comm_error_sticky(comm_error_sticky),
        .lease_expired_sticky(lease_expired_sticky),
        .pwm_busy(pwm_busy)
    );

endmodule
