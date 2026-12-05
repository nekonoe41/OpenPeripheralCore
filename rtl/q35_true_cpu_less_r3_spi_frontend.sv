`timescale 1ns/1ps

// Generic oversampling front-end used for architecture simulation.  The exact
// PIC18F56Q35 CLB/CLC mapping may use native hardware clocks/edges, but it must
// preserve this event contract and the documented timing margin.
module q35_true_cpu_less_r3_spi_frontend (
    input  logic       clk,
    input  logic       reset_n,
    input  logic       ss_n_async,
    input  logic       sck_async,
    input  logic       mosi_async,
    input  logic       lease_timeout_async,
    input  logic       pwm_apply_done_async,
    input  logic [9:0] adc_result_async,
    input  logic       adc_valid_async,

    output logic       frame_start_pulse,
    output logic       sample_bit_pulse,
    output logic       frame_end_pulse,
    output logic       mosi_bit,
    output logic       lease_timeout_pulse,
    output logic       pwm_apply_done_pulse,
    output logic [9:0] adc_result,
    output logic       adc_valid
);

    logic ss_meta, ss_sync, ss_prev;
    logic sck_meta, sck_sync, sck_prev;
    logic mosi_meta, mosi_sync;
    logic timeout_meta, timeout_sync, timeout_prev;
    logic pwm_done_meta, pwm_done_sync, pwm_done_prev;
    logic adc_valid_meta, adc_valid_sync;
    logic [9:0] adc_meta, adc_sync;

    always_ff @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            ss_meta <= 1'b1;
            ss_sync <= 1'b1;
            ss_prev <= 1'b1;
            sck_meta <= 1'b0;
            sck_sync <= 1'b0;
            sck_prev <= 1'b0;
            mosi_meta <= 1'b0;
            mosi_sync <= 1'b0;
            timeout_meta <= 1'b0;
            timeout_sync <= 1'b0;
            timeout_prev <= 1'b0;
            pwm_done_meta <= 1'b0;
            pwm_done_sync <= 1'b0;
            pwm_done_prev <= 1'b0;
            adc_valid_meta <= 1'b0;
            adc_valid_sync <= 1'b0;
            adc_meta <= 10'h000;
            adc_sync <= 10'h000;
            frame_start_pulse <= 1'b0;
            sample_bit_pulse <= 1'b0;
            frame_end_pulse <= 1'b0;
            mosi_bit <= 1'b0;
            lease_timeout_pulse <= 1'b0;
            pwm_apply_done_pulse <= 1'b0;
            adc_result <= 10'h000;
            adc_valid <= 1'b0;
        end else begin
            ss_meta <= ss_n_async;
            ss_sync <= ss_meta;
            ss_prev <= ss_sync;
            sck_meta <= sck_async;
            sck_sync <= sck_meta;
            sck_prev <= sck_sync;
            mosi_meta <= mosi_async;
            mosi_sync <= mosi_meta;
            timeout_meta <= lease_timeout_async;
            timeout_sync <= timeout_meta;
            timeout_prev <= timeout_sync;
            pwm_done_meta <= pwm_apply_done_async;
            pwm_done_sync <= pwm_done_meta;
            pwm_done_prev <= pwm_done_sync;
            adc_valid_meta <= adc_valid_async;
            adc_valid_sync <= adc_valid_meta;
            adc_meta <= adc_result_async;
            adc_sync <= adc_meta;

            frame_start_pulse <= ss_prev && !ss_sync;
            frame_end_pulse <= !ss_prev && ss_sync;
            sample_bit_pulse <= !sck_prev && sck_sync && !ss_prev;
            mosi_bit <= mosi_sync;
            lease_timeout_pulse <= !timeout_prev && timeout_sync;
            pwm_apply_done_pulse <= !pwm_done_prev && pwm_done_sync;
            adc_result <= adc_sync;
            adc_valid <= adc_valid_sync;
        end
    end

endmodule
