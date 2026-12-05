`timescale 1ns/1ps

module tb_q35_true_cpu_less_r3_top_final;
    logic clk = 1'b0;
    always #5 clk = ~clk;

    logic reset_n = 1'b0;
    logic ss_n = 1'b1;
    logic sck = 1'b0;
    logic mosi = 1'b0;
    logic lease_timeout = 1'b0;
    logic pwm_apply_done = 1'b0;
    logic [9:0] adc_result_in = 10'h000;
    logic adc_valid_in = 1'b0;

    logic miso;
    logic accepted_pulse;
    logic frame_error_pulse;
    logic lease_reload_pulse;
    logic pwm_update_pulse;
    logic pwm_disable_pulse;
    logic adc_trigger_pulse;
    logic response_abort;
    logic [7:0] ack_sequence;
    logic [7:0] accepted_gpio;
    logic [7:0] accepted_pwm;
    logic [7:0] logical_gpio_out;
    logic [7:0] pwm_duty_out;
    logic pwm_output_gate;
    logic output_enabled;
    logic lease_active;
    logic comm_error_sticky;
    logic lease_expired_sticky;
    logic pwm_busy;

    q35_true_cpu_less_r3_top_v2 dut (
        .clk(clk), .reset_n(reset_n), .ss_n(ss_n), .sck(sck), .mosi(mosi),
        .miso(miso), .lease_timeout(lease_timeout),
        .pwm_apply_done(pwm_apply_done), .adc_result_in(adc_result_in),
        .adc_valid_in(adc_valid_in), .accepted_pulse(accepted_pulse),
        .frame_error_pulse(frame_error_pulse),
        .lease_reload_pulse(lease_reload_pulse),
        .pwm_update_pulse(pwm_update_pulse),
        .pwm_disable_pulse(pwm_disable_pulse),
        .adc_trigger_pulse(adc_trigger_pulse),
        .response_abort(response_abort), .ack_sequence(ack_sequence),
        .accepted_gpio(accepted_gpio), .accepted_pwm(accepted_pwm),
        .logical_gpio_out(logical_gpio_out), .pwm_duty_out(pwm_duty_out),
        .pwm_output_gate(pwm_output_gate), .output_enabled(output_enabled),
        .lease_active(lease_active), .comm_error_sticky(comm_error_sticky),
        .lease_expired_sticky(lease_expired_sticky), .pwm_busy(pwm_busy)
    );

    function automatic [7:0] crc8_56(input logic [55:0] data);
        logic [7:0] crc;
        logic feedback;
        integer i;
        begin
            crc = 8'h00;
            for (i = 55; i >= 0; i = i - 1) begin
                feedback = crc[7] ^ data[i];
                crc = {crc[6:0], 1'b0};
                if (feedback)
                    crc = crc ^ 8'h07;
            end
            crc8_56 = crc;
        end
    endfunction

    function automatic [63:0] make_command(
        input logic [7:0] seq_value,
        input logic [7:0] flags,
        input logic [7:0] gpio,
        input logic [7:0] pwm
    );
        logic [55:0] prefix;
        begin
            prefix = {8'hA5, seq_value, flags, gpio, pwm, 8'h02, 8'h00};
            make_command = {prefix, crc8_56(prefix)};
        end
    endfunction

    function automatic response_crc_ok(input logic [63:0] frame);
        begin
            response_crc_ok =
                frame[63:56] == 8'h5A && crc8_56(frame[63:8]) == frame[7:0];
        end
    endfunction

    task automatic raw_transfer(
        input logic [79:0] stream,
        input integer nbits,
        output logic [63:0] rx
    );
        integer i;
        begin
            rx = 64'h0;
            sck = 1'b0;
            ss_n = 1'b0;
            #300;
            for (i = 0; i < nbits; i = i + 1) begin
                mosi = stream[79-i];
                #200;
                sck = 1'b1;
                #1;
                if (i < 64)
                    rx[63-i] = miso;
                #199;
                sck = 1'b0;
                #200;
            end
            #200;
            ss_n = 1'b1;
            #1000;
        end
    endtask

    logic [63:0] command;
    logic [79:0] stream;
    logic [63:0] rx;

    initial begin
        $dumpfile("build/q35-true-cpu-less-r3/top-final.vcd");
        $dumpvars(0, tb_q35_true_cpu_less_r3_top_final);

        #100;
        reset_n = 1'b1;
        #500;

        command = make_command(8'h01, 8'h01, 8'hA5, 8'h80);
        if (command !== 64'hA50101A58002005A)
            $fatal(1, "known vector mismatch: %h", command);
        stream = {command, 16'h0000};
        raw_transfer(stream, 64, rx);
        if (!response_crc_ok(rx) || rx[55:48] !== 8'hFF)
            $fatal(1, "boot response invalid: %h", rx);
        if (ack_sequence !== 8'h01 || accepted_gpio !== 8'hA5 ||
            accepted_pwm !== 8'h80 || logical_gpio_out !== 8'hA5)
            $fatal(1, "raw valid transaction failed");

        command = make_command(8'h02, 8'h01, 8'h5A, 8'h40);
        stream = {command, 16'h0000};
        raw_transfer(stream, 56, rx);
        if (ack_sequence !== 8'h01)
            $fatal(1, "short raw transaction committed");
        raw_transfer(stream, 72, rx);
        if (ack_sequence !== 8'h01)
            $fatal(1, "long raw transaction committed");
        raw_transfer(stream, 64, rx);
        if (ack_sequence !== 8'h02 || accepted_gpio !== 8'h5A ||
            accepted_pwm !== 8'h40)
            $fatal(1, "raw parser did not recover on next SS");

        lease_timeout = 1'b1;
        #100;
        lease_timeout = 1'b0;
        #500;
        if (output_enabled || lease_active || logical_gpio_out !== 8'h00 ||
            !lease_expired_sticky)
            $fatal(1, "raw timeout event failed safe-state gate");

        $display("Q35 true CPU-less R3 raw SPI tests: PASS");
        $finish;
    end
endmodule
