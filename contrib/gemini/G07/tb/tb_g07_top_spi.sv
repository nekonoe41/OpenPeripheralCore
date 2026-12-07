`timescale 1ns/1ps

// Isolated raw-SPI top-level regression comparing base top vs G07 top.
module tb_g07_top_spi;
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

    logic       ref_miso, ref_acc_p, ref_err_p, ref_rel_p, ref_pwmu_p, ref_pwmd_p, ref_adc_p, ref_abort;
    logic [7:0] ref_ack, ref_gpio, ref_pwm, ref_lgpio, ref_duty;
    logic       ref_gate, ref_en, ref_lease, ref_cerr, ref_lexp, ref_busy;

    logic       g07_miso, g07_acc_p, g07_err_p, g07_rel_p, g07_pwmu_p, g07_pwmd_p, g07_adc_p, g07_abort;
    logic [7:0] g07_ack, g07_gpio, g07_pwm, g07_lgpio, g07_duty;
    logic       g07_gate, g07_en, g07_lease, g07_cerr, g07_lexp, g07_busy;

    q35_true_cpu_less_r3_top_v2 dut_ref (
        .clk(clk), .reset_n(reset_n), .ss_n(ss_n), .sck(sck), .mosi(mosi),
        .miso(ref_miso), .lease_timeout(lease_timeout),
        .pwm_apply_done(pwm_apply_done), .adc_result_in(adc_result_in),
        .adc_valid_in(adc_valid_in), .accepted_pulse(ref_acc_p),
        .frame_error_pulse(ref_err_p), .lease_reload_pulse(ref_rel_p),
        .pwm_update_pulse(ref_pwmu_p), .pwm_disable_pulse(ref_pwmd_p),
        .adc_trigger_pulse(ref_adc_p), .response_abort(ref_abort),
        .ack_sequence(ref_ack), .accepted_gpio(ref_gpio), .accepted_pwm(ref_pwm),
        .logical_gpio_out(ref_lgpio), .pwm_duty_out(ref_duty),
        .pwm_output_gate(ref_gate), .output_enabled(ref_en),
        .lease_active(ref_lease), .comm_error_sticky(ref_cerr),
        .lease_expired_sticky(ref_lexp), .pwm_busy(ref_busy)
    );

    q35_true_cpu_less_r3_top_v2_g07 dut_g07 (
        .clk(clk), .reset_n(reset_n), .ss_n(ss_n), .sck(sck), .mosi(mosi),
        .miso(g07_miso), .lease_timeout(lease_timeout),
        .pwm_apply_done(pwm_apply_done), .adc_result_in(adc_result_in),
        .adc_valid_in(adc_valid_in), .accepted_pulse(g07_acc_p),
        .frame_error_pulse(g07_err_p), .lease_reload_pulse(g07_rel_p),
        .pwm_update_pulse(g07_pwmu_p), .pwm_disable_pulse(g07_pwmd_p),
        .adc_trigger_pulse(g07_adc_p), .response_abort(g07_abort),
        .ack_sequence(g07_ack), .accepted_gpio(g07_gpio), .accepted_pwm(g07_pwm),
        .logical_gpio_out(g07_lgpio), .pwm_duty_out(g07_duty),
        .pwm_output_gate(g07_gate), .output_enabled(g07_en),
        .lease_active(g07_lease), .comm_error_sticky(g07_cerr),
        .lease_expired_sticky(g07_lexp), .pwm_busy(g07_busy)
    );

    integer top_checks = 0;
    always @(posedge clk) begin
        if (reset_n) begin
            #1;
            top_checks = top_checks + 1;
            if (g07_miso !== ref_miso || g07_acc_p !== ref_acc_p ||
                g07_err_p !== ref_err_p || g07_rel_p !== ref_rel_p ||
                g07_pwmu_p !== ref_pwmu_p || g07_pwmd_p !== ref_pwmd_p ||
                g07_adc_p !== ref_adc_p || g07_abort !== ref_abort ||
                g07_ack !== ref_ack || g07_gpio !== ref_gpio ||
                g07_pwm !== ref_pwm || g07_lgpio !== ref_lgpio ||
                g07_duty !== ref_duty || g07_gate !== ref_gate ||
                g07_en !== ref_en || g07_lease !== ref_lease ||
                g07_cerr !== ref_cerr || g07_lexp !== ref_lexp ||
                g07_busy !== ref_busy) begin
                $fatal(1, "TOP EQUIV MISMATCH at t=%0t", $time);
            end
        end
    end

    function automatic [7:0] crc8_56(input logic [55:0] data);
        logic [7:0] crc;
        logic feedback;
        integer i;
        begin
            crc = 8'h00;
            for (i = 55; i >= 0; i = i - 1) begin
                feedback = crc[7] ^ data[i];
                crc = {crc[6:0], 1'b0};
                if (feedback) crc = crc ^ 8'h07;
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
                if (i < 64) rx[63-i] = g07_miso;
                #199;
                sck = 1'b0;
                #200;
            end
            #200;
            ss_n = 1'b1;
            #1000;
        end
    endtask

    logic [63:0] command, rx;
    logic [79:0] stream;

    initial begin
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
        if (g07_ack !== 8'h01 || g07_gpio !== 8'hA5 || g07_pwm !== 8'h80 || g07_lgpio !== 8'hA5)
            $fatal(1, "raw valid transaction failed");

        command = make_command(8'h02, 8'h01, 8'h5A, 8'h40);
        stream = {command, 16'h0000};
        raw_transfer(stream, 56, rx);
        if (g07_ack !== 8'h01) $fatal(1, "short raw transaction committed");
        raw_transfer(stream, 72, rx);
        if (g07_ack !== 8'h01) $fatal(1, "long raw transaction committed");
        raw_transfer(stream, 64, rx);
        if (g07_ack !== 8'h02 || g07_gpio !== 8'h5A || g07_pwm !== 8'h40)
            $fatal(1, "raw parser recovery failed");

        lease_timeout = 1'b1;
        #100;
        lease_timeout = 1'b0;
        #500;
        if (g07_en || g07_lease || g07_lgpio !== 8'h00 || !g07_lexp)
            $fatal(1, "raw timeout safe-state failed");

        $display("G07 dual-instance top raw-SPI equivalence & regression: PASS (%0d clock checks)", top_checks);
        $finish;
    end
endmodule
