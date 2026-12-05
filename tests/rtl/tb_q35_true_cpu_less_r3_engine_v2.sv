`timescale 1ns/1ps

module tb_q35_true_cpu_less_r3_engine_v2;
    logic clk = 1'b0;
    always #5 clk = ~clk;

    logic reset_n = 1'b0;
    logic frame_start = 1'b0;
    logic sample_bit = 1'b0;
    logic frame_end = 1'b0;
    logic mosi_bit = 1'b0;
    logic timeout_pulse = 1'b0;
    logic pwm_done_pulse = 1'b0;
    logic [9:0] adc_result = 10'h000;
    logic adc_valid = 1'b0;

    logic miso_bit;
    logic frame_active;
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

    q35_true_cpu_less_r3_engine_v2 dut (
        .clk(clk),
        .reset_n(reset_n),
        .frame_start_pulse(frame_start),
        .sample_bit_pulse(sample_bit),
        .frame_end_pulse(frame_end),
        .mosi_bit(mosi_bit),
        .lease_timeout_pulse(timeout_pulse),
        .pwm_apply_done_pulse(pwm_done_pulse),
        .adc_result(adc_result),
        .adc_valid(adc_valid),
        .miso_bit(miso_bit),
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

    function automatic [63:0] command_frame(
        input logic [7:0] seq_value,
        input logic [7:0] flags,
        input logic [7:0] gpio,
        input logic [7:0] pwm,
        input logic [7:0] version,
        input logic [7:0] reserved
    );
        logic [55:0] prefix;
        begin
            prefix = {8'hA5, seq_value, flags, gpio, pwm, version, reserved};
            command_frame = {prefix, crc8_56(prefix)};
        end
    endfunction

    function automatic response_crc_ok(input logic [63:0] frame);
        begin
            response_crc_ok =
                (frame[63:56] == 8'h5A) &&
                (crc8_56(frame[63:8]) == frame[7:0]);
        end
    endfunction

    task automatic one_cycle(
        input logic start_value,
        input logic sample_value,
        input logic end_value,
        input logic mosi_value,
        input logic timeout_value,
        input logic pwm_done_value,
        output logic sampled_miso
    );
        begin
            @(negedge clk);
            frame_start = start_value;
            sample_bit = sample_value;
            frame_end = end_value;
            mosi_bit = mosi_value;
            timeout_pulse = timeout_value;
            pwm_done_pulse = pwm_done_value;
            #1;
            sampled_miso = miso_bit;
            @(posedge clk);
            #1;
            frame_start = 1'b0;
            sample_bit = 1'b0;
            frame_end = 1'b0;
            timeout_pulse = 1'b0;
            pwm_done_pulse = 1'b0;
        end
    endtask

    task automatic begin_frame;
        logic unused;
        begin
            one_cycle(1'b1, 1'b0, 1'b0, 1'b0, 1'b0, 1'b0, unused);
        end
    endtask

    task automatic send_transaction(
        input logic [63:0] tx,
        input integer nbits,
        input logic end_on_last_sample,
        input logic timeout_on_last_sample,
        input logic pwm_done_on_last_sample,
        output logic [63:0] rx
    );
        integer i;
        logic sampled;
        begin
            rx = 64'h0;
            begin_frame();
            for (i = 0; i < nbits; i = i + 1) begin
                one_cycle(
                    1'b0,
                    1'b1,
                    end_on_last_sample && (i == nbits - 1),
                    (i < 64) ? tx[63-i] : 1'b0,
                    timeout_on_last_sample && (i == nbits - 1),
                    pwm_done_on_last_sample && (i == nbits - 1),
                    sampled
                );
                if (i < 64)
                    rx[63-i] = sampled;
            end
            if (!end_on_last_sample)
                one_cycle(1'b0, 1'b0, 1'b1, 1'b0, 1'b0, 1'b0, sampled);
            repeat (3) @(posedge clk);
        end
    endtask

    logic [63:0] tx;
    logic [63:0] rx;
    logic [63:0] aborted_rx;
    logic [7:0] saved_ack;
    logic [7:0] saved_gpio;
    logic [7:0] saved_pwm;
    logic sampled;
    integer i;

    initial begin
        $dumpfile("build/q35-true-cpu-less-r3/engine-v2.vcd");
        $dumpvars(0, tb_q35_true_cpu_less_r3_engine_v2);

        repeat (5) @(posedge clk);
        reset_n = 1'b1;
        repeat (3) @(posedge clk);

        if (ack_sequence !== 8'hFF || output_enabled || lease_active ||
            logical_gpio_out !== 8'h00 || pwm_output_gate)
            $fatal(1, "unsafe reset state");

        tx = command_frame(8'h01, 8'h01, 8'hA5, 8'h80, 8'h02, 8'h00);
        if (tx !== 64'hA50101A58002005A)
            $fatal(1, "known command vector mismatch: %h", tx);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (!response_crc_ok(rx) || rx[55:48] !== 8'hFF)
            $fatal(1, "boot delayed response invalid: %h", rx);
        if (ack_sequence !== 8'h01 || accepted_gpio !== 8'hA5 ||
            accepted_pwm !== 8'h80 || !output_enabled || !lease_active ||
            logical_gpio_out !== 8'hA5 || !pwm_output_gate)
            $fatal(1, "valid enable failed");

        tx = command_frame(8'h02, 8'h01, 8'hA5, 8'h80, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b1, 1'b0, 1'b0, rx);
        if (!response_crc_ok(rx) || rx[55:48] !== 8'h01 ||
            rx[39:32] !== 8'hA5 || rx[31:24] !== 8'h80 ||
            rx[23:16] !== 8'hA5)
            $fatal(1, "accepted response mismatch: %h", rx);

        saved_ack = ack_sequence;
        saved_gpio = accepted_gpio;
        saved_pwm = accepted_pwm;
        tx = command_frame(8'h03, 8'h01, 8'h5A, 8'h40, 8'h02, 8'h00);
        tx[0] = ~tx[0];
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (ack_sequence !== saved_ack || accepted_gpio !== saved_gpio ||
            accepted_pwm !== saved_pwm || !comm_error_sticky)
            $fatal(1, "bad CRC altered accepted state");

        tx = command_frame(8'h04, 8'h01, 8'h33, 8'h44, 8'h01, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (ack_sequence !== saved_ack || accepted_gpio !== saved_gpio)
            $fatal(1, "protocol-v1 frame committed");

        tx = command_frame(8'h05, 8'h01, 8'h0F, 8'h70, 8'h02, 8'h00);
        send_transaction(tx, 32, 1'b0, 1'b0, 1'b0, rx);
        if (ack_sequence !== saved_ack)
            $fatal(1, "short frame committed");
        send_transaction(tx, 72, 1'b0, 1'b0, 1'b0, rx);
        if (ack_sequence !== saved_ack)
            $fatal(1, "long frame committed");
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (ack_sequence !== 8'h05 || accepted_gpio !== 8'h0F ||
            accepted_pwm !== 8'h70)
            $fatal(1, "next-frame recovery failed");

        // Model the PWM period boundary before requesting another duty change.
        one_cycle(1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b1, sampled);
        if (pwm_busy)
            $fatal(1, "recovered PWM apply-done did not clear busy");

        tx = command_frame(8'h06, 8'h03, 8'h0F, 8'h70, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (comm_error_sticky || lease_expired_sticky)
            $fatal(1, "accepted CLEAR_STICKY failed");

        tx = command_frame(8'h07, 8'h01, 8'h22, 8'h71, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (!pwm_busy || accepted_pwm !== 8'h71)
            $fatal(1, "changed PWM did not enter busy state");
        saved_ack = ack_sequence;
        saved_gpio = accepted_gpio;
        saved_pwm = accepted_pwm;
        tx = command_frame(8'h08, 8'h01, 8'h99, 8'h72, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (ack_sequence !== saved_ack || accepted_gpio !== saved_gpio ||
            accepted_pwm !== saved_pwm)
            $fatal(1, "PWM-busy reject had partial effects");

        one_cycle(1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b1, sampled);
        if (pwm_busy)
            $fatal(1, "PWM apply-done did not clear busy");
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (ack_sequence !== 8'h08 || accepted_gpio !== 8'h99 ||
            accepted_pwm !== 8'h72 || !pwm_busy)
            $fatal(1, "PWM retry failed");

        tx = command_frame(8'h09, 8'h01, 8'h55, 8'h72, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (ack_sequence !== 8'h09 || accepted_gpio !== 8'h55 || !pwm_busy)
            $fatal(1, "same-PWM GPIO update was blocked");

        tx = command_frame(8'h0A, 8'h01, 8'h56, 8'h73, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b1, 1'b0, 1'b1, rx);
        if (ack_sequence !== 8'h0A || accepted_pwm !== 8'h73 || !pwm_busy)
            $fatal(1, "coincident PWM done/new update priority failed");

        adc_result = 10'h234;
        adc_valid = 1'b1;
        tx = command_frame(8'h0B, 8'h01, 8'h56, 8'h73, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (!response_crc_ok(rx) || rx[47:46] !== 2'b10 ||
            !rx[42] || rx[15:8] !== 8'h34)
            $fatal(1, "ADC response mismatch: %h", rx);

        // Timeout before frame_end invalidates both response and command.
        begin_frame();
        aborted_rx = 64'h0;
        for (i = 0; i < 64; i = i + 1) begin
            if (i == 20)
                one_cycle(1'b0, 1'b0, 1'b0, 1'b0, 1'b1, 1'b0, sampled);
            one_cycle(1'b0, 1'b1, 1'b0, tx[63-i], 1'b0, 1'b0, sampled);
            aborted_rx[63-i] = sampled;
        end
        one_cycle(1'b0, 1'b0, 1'b1, 1'b0, 1'b0, 1'b0, sampled);
        repeat (2) @(posedge clk);
        if (response_crc_ok(aborted_rx))
            $fatal(1, "aborted response unexpectedly validated: %h", aborted_rx);
        if (output_enabled || lease_active || logical_gpio_out !== 8'h00 ||
            accepted_gpio !== 8'h00 || accepted_pwm !== 8'h00 ||
            !lease_expired_sticky)
            $fatal(1, "timeout-interrupted command was not rejected safe");

        // Exact coincidence is timer-first then accepted-command-second.
        tx = command_frame(8'h0C, 8'h01, 8'hCC, 8'h80, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b1, 1'b1, 1'b0, rx);
        if (ack_sequence !== 8'h0C || !output_enabled || !lease_active ||
            accepted_gpio !== 8'hCC || accepted_pwm !== 8'h80 || pwm_busy)
            $fatal(1, "timeout/frame-end coincidence priority failed");

        $display("Q35 true CPU-less R3 final engine RTL tests: PASS");
        $finish;
    end
endmodule
