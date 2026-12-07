`timescale 1ns/1ps

// Dual-instance cycle-accurate equivalence and regression testbench:
// compares the unmodified base engine (q35_true_cpu_less_r3_engine_v2) against
// the G07 isolated engine (q35_true_cpu_less_r3_engine_v2_g07) on every clock
// edge across all 20 outputs while checking protocol invariants.
module tb_g07_equivalence;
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

    // Reference (base SHA 6b85fc88...) outputs
    logic       ref_miso_bit, ref_frame_active, ref_accepted_pulse, ref_frame_error_pulse;
    logic       ref_lease_reload_pulse, ref_pwm_update_pulse, ref_pwm_disable_pulse;
    logic       ref_adc_trigger_pulse, ref_response_abort;
    logic [7:0] ref_ack_sequence, ref_accepted_gpio, ref_accepted_pwm;
    logic [7:0] ref_logical_gpio_out, ref_pwm_duty_out;
    logic       ref_pwm_output_gate, ref_output_enabled, ref_lease_active;
    logic       ref_comm_error_sticky, ref_lease_expired_sticky, ref_pwm_busy;

    // G07 isolated candidate outputs
    logic       g07_miso_bit, g07_frame_active, g07_accepted_pulse, g07_frame_error_pulse;
    logic       g07_lease_reload_pulse, g07_pwm_update_pulse, g07_pwm_disable_pulse;
    logic       g07_adc_trigger_pulse, g07_response_abort;
    logic [7:0] g07_ack_sequence, g07_accepted_gpio, g07_accepted_pwm;
    logic [7:0] g07_logical_gpio_out, g07_pwm_duty_out;
    logic       g07_pwm_output_gate, g07_output_enabled, g07_lease_active;
    logic       g07_comm_error_sticky, g07_lease_expired_sticky, g07_pwm_busy;

    q35_true_cpu_less_r3_engine_v2 dut_ref (
        .clk(clk), .reset_n(reset_n),
        .frame_start_pulse(frame_start), .sample_bit_pulse(sample_bit),
        .frame_end_pulse(frame_end), .mosi_bit(mosi_bit),
        .lease_timeout_pulse(timeout_pulse), .pwm_apply_done_pulse(pwm_done_pulse),
        .adc_result(adc_result), .adc_valid(adc_valid),
        .miso_bit(ref_miso_bit), .frame_active(ref_frame_active),
        .accepted_pulse(ref_accepted_pulse), .frame_error_pulse(ref_frame_error_pulse),
        .lease_reload_pulse(ref_lease_reload_pulse), .pwm_update_pulse(ref_pwm_update_pulse),
        .pwm_disable_pulse(ref_pwm_disable_pulse), .adc_trigger_pulse(ref_adc_trigger_pulse),
        .response_abort(ref_response_abort), .ack_sequence(ref_ack_sequence),
        .accepted_gpio(ref_accepted_gpio), .accepted_pwm(ref_accepted_pwm),
        .logical_gpio_out(ref_logical_gpio_out), .pwm_duty_out(ref_pwm_duty_out),
        .pwm_output_gate(ref_pwm_output_gate), .output_enabled(ref_output_enabled),
        .lease_active(ref_lease_active), .comm_error_sticky(ref_comm_error_sticky),
        .lease_expired_sticky(ref_lease_expired_sticky), .pwm_busy(ref_pwm_busy)
    );

    q35_true_cpu_less_r3_engine_v2_g07 dut_g07 (
        .clk(clk), .reset_n(reset_n),
        .frame_start_pulse(frame_start), .sample_bit_pulse(sample_bit),
        .frame_end_pulse(frame_end), .mosi_bit(mosi_bit),
        .lease_timeout_pulse(timeout_pulse), .pwm_apply_done_pulse(pwm_done_pulse),
        .adc_result(adc_result), .adc_valid(adc_valid),
        .miso_bit(g07_miso_bit), .frame_active(g07_frame_active),
        .accepted_pulse(g07_accepted_pulse), .frame_error_pulse(g07_frame_error_pulse),
        .lease_reload_pulse(g07_lease_reload_pulse), .pwm_update_pulse(g07_pwm_update_pulse),
        .pwm_disable_pulse(g07_pwm_disable_pulse), .adc_trigger_pulse(g07_adc_trigger_pulse),
        .response_abort(g07_response_abort), .ack_sequence(g07_ack_sequence),
        .accepted_gpio(g07_accepted_gpio), .accepted_pwm(g07_accepted_pwm),
        .logical_gpio_out(g07_logical_gpio_out), .pwm_duty_out(g07_pwm_duty_out),
        .pwm_output_gate(g07_pwm_output_gate), .output_enabled(g07_output_enabled),
        .lease_active(g07_lease_active), .comm_error_sticky(g07_comm_error_sticky),
        .lease_expired_sticky(g07_lease_expired_sticky), .pwm_busy(g07_pwm_busy)
    );

    integer cycle_checks = 0;

    task automatic check_equiv(input string tag);
        begin
            cycle_checks = cycle_checks + 1;
            if (g07_miso_bit !== ref_miso_bit ||
                g07_frame_active !== ref_frame_active ||
                g07_accepted_pulse !== ref_accepted_pulse ||
                g07_frame_error_pulse !== ref_frame_error_pulse ||
                g07_lease_reload_pulse !== ref_lease_reload_pulse ||
                g07_pwm_update_pulse !== ref_pwm_update_pulse ||
                g07_pwm_disable_pulse !== ref_pwm_disable_pulse ||
                g07_adc_trigger_pulse !== ref_adc_trigger_pulse ||
                g07_response_abort !== ref_response_abort ||
                g07_ack_sequence !== ref_ack_sequence ||
                g07_accepted_gpio !== ref_accepted_gpio ||
                g07_accepted_pwm !== ref_accepted_pwm ||
                g07_logical_gpio_out !== ref_logical_gpio_out ||
                g07_pwm_duty_out !== ref_pwm_duty_out ||
                g07_pwm_output_gate !== ref_pwm_output_gate ||
                g07_output_enabled !== ref_output_enabled ||
                g07_lease_active !== ref_lease_active ||
                g07_comm_error_sticky !== ref_comm_error_sticky ||
                g07_lease_expired_sticky !== ref_lease_expired_sticky ||
                g07_pwm_busy !== ref_pwm_busy) begin
                $fatal(1, "EQUIV MISMATCH at %s (t=%0t): miso=%b/%b ack=%h/%h gpio=%h/%h pwm=%h/%h en=%b/%b err=%b/%b exp=%b/%b busy=%b/%b abort=%b/%b",
                    tag, $time,
                    g07_miso_bit, ref_miso_bit,
                    g07_ack_sequence, ref_ack_sequence,
                    g07_accepted_gpio, ref_accepted_gpio,
                    g07_accepted_pwm, ref_accepted_pwm,
                    g07_output_enabled, ref_output_enabled,
                    g07_comm_error_sticky, ref_comm_error_sticky,
                    g07_lease_expired_sticky, ref_lease_expired_sticky,
                    g07_pwm_busy, ref_pwm_busy,
                    g07_response_abort, ref_response_abort);
            end
        end
    endtask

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
        input logic [7:0] magic,
        input logic [7:0] seq_value,
        input logic [7:0] flags,
        input logic [7:0] gpio,
        input logic [7:0] pwm,
        input logic [7:0] version,
        input logic [7:0] reserved
    );
        logic [55:0] prefix;
        begin
            prefix = {magic, seq_value, flags, gpio, pwm, version, reserved};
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
            check_equiv("pre_edge");
            sampled_miso = g07_miso_bit;
            @(posedge clk);
            #1;
            check_equiv("post_edge");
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
            repeat (3) begin
                @(posedge clk);
                #1;
                check_equiv("idle_post");
            end
        end
    endtask

    logic [63:0] tx, rx, aborted_rx;
    logic [7:0] saved_ack, saved_gpio, saved_pwm;
    logic sampled;
    integer i, k, n;
    logic [31:0] prng = 32'h35071280;
    logic [63:0] corrupt;

    initial begin
        repeat (5) @(posedge clk);
        reset_n = 1'b1;
        repeat (3) begin
            @(posedge clk);
            #1;
            check_equiv("reset_release");
        end

        if (g07_ack_sequence !== 8'hFF || g07_output_enabled || g07_lease_active ||
            g07_logical_gpio_out !== 8'h00 || g07_pwm_output_gate)
            $fatal(1, "unsafe reset state");

        // 1. Known vector A5 01 01 A5 80 02 00 5A
        tx = command_frame(8'hA5, 8'h01, 8'h01, 8'hA5, 8'h80, 8'h02, 8'h00);
        if (tx !== 64'hA50101A58002005A)
            $fatal(1, "known command vector mismatch: %h", tx);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (!response_crc_ok(rx) || rx[55:48] !== 8'hFF)
            $fatal(1, "boot delayed response invalid: %h", rx);
        if (g07_ack_sequence !== 8'h01 || g07_accepted_gpio !== 8'hA5 ||
            g07_accepted_pwm !== 8'h80 || !g07_output_enabled || !g07_lease_active ||
            g07_logical_gpio_out !== 8'hA5 || !g07_pwm_output_gate)
            $fatal(1, "valid enable failed");

        // 2. Coincident last-bit & frame_end
        tx = command_frame(8'hA5, 8'h02, 8'h01, 8'hA5, 8'h80, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b1, 1'b0, 1'b0, rx);
        if (!response_crc_ok(rx) || rx[55:48] !== 8'h01 ||
            rx[39:32] !== 8'hA5 || rx[31:24] !== 8'h80 || rx[23:16] !== 8'hA5)
            $fatal(1, "accepted response mismatch: %h", rx);

        // 3. Bad CRC
        saved_ack = g07_ack_sequence;
        saved_gpio = g07_accepted_gpio;
        saved_pwm = g07_accepted_pwm;
        tx = command_frame(8'hA5, 8'h03, 8'h01, 8'h5A, 8'h40, 8'h02, 8'h00);
        tx[0] = ~tx[0];
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== saved_ack || !g07_comm_error_sticky)
            $fatal(1, "bad CRC altered state");

        // 4. Bad magic, bad flags upper bits, bad version, bad reserved
        tx = command_frame(8'h5A, 8'h04, 8'h01, 8'h11, 8'h22, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== saved_ack) $fatal(1, "bad magic committed");

        tx = command_frame(8'hA5, 8'h04, 8'h05, 8'h11, 8'h22, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== saved_ack) $fatal(1, "bad flags committed");

        tx = command_frame(8'hA5, 8'h04, 8'h01, 8'h33, 8'h44, 8'h01, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== saved_ack) $fatal(1, "protocol-v1 committed");

        tx = command_frame(8'hA5, 8'h04, 8'h01, 8'h33, 8'h44, 8'h02, 8'h01);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== saved_ack) $fatal(1, "bad reserved committed");

        // 5. Short (32-bit), long (72-bit), and recovery (64-bit)
        tx = command_frame(8'hA5, 8'h05, 8'h01, 8'h0F, 8'h70, 8'h02, 8'h00);
        send_transaction(tx, 32, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== saved_ack) $fatal(1, "short frame committed");
        send_transaction(tx, 72, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== saved_ack) $fatal(1, "long frame committed");
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== 8'h05 || g07_accepted_gpio !== 8'h0F || g07_accepted_pwm !== 8'h70)
            $fatal(1, "next-frame recovery failed");

        // 6. PWM apply-done & CLEAR_STICKY
        one_cycle(1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b1, sampled);
        tx = command_frame(8'hA5, 8'h06, 8'h03, 8'h0F, 8'h70, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_comm_error_sticky || g07_lease_expired_sticky)
            $fatal(1, "CLEAR_STICKY failed");

        // 7. PWM busy reject, retry, same-PWM GPIO update, coincident PWM done
        tx = command_frame(8'hA5, 8'h07, 8'h01, 8'h22, 8'h71, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (!g07_pwm_busy || g07_accepted_pwm !== 8'h71)
            $fatal(1, "PWM busy not set");

        tx = command_frame(8'hA5, 8'h08, 8'h01, 8'h99, 8'h72, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== 8'h07 || g07_accepted_pwm !== 8'h71)
            $fatal(1, "PWM-busy reject had partial effects");

        one_cycle(1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b1, sampled);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== 8'h08 || g07_accepted_pwm !== 8'h72 || !g07_pwm_busy)
            $fatal(1, "PWM retry failed");

        tx = command_frame(8'hA5, 8'h09, 8'h01, 8'h55, 8'h72, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== 8'h09 || g07_accepted_gpio !== 8'h55 || !g07_pwm_busy)
            $fatal(1, "same-PWM GPIO update blocked");

        tx = command_frame(8'hA5, 8'h0A, 8'h01, 8'h56, 8'h73, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b1, 1'b0, 1'b1, rx);
        if (g07_ack_sequence !== 8'h0A || g07_accepted_pwm !== 8'h73 || !g07_pwm_busy)
            $fatal(1, "coincident PWM done/update failed");

        // 8. ADC snapshot mid-frame invariance (change adc_result & pwm_done mid-frame)
        adc_result = 10'h234;
        adc_valid = 1'b1;
        tx = command_frame(8'hA5, 8'h0B, 8'h01, 8'h56, 8'h73, 8'h02, 8'h00);
        begin_frame();
        rx = 64'h0;
        for (i = 0; i < 64; i = i + 1) begin
            if (i == 10) begin
                adc_result = 10'h1FF;
                adc_valid = 1'b0;
                one_cycle(1'b0, 1'b0, 1'b0, 1'b0, 1'b0, 1'b1, sampled); // pwm_done mid-frame
            end
            one_cycle(1'b0, 1'b1, 1'b0, tx[63-i], 1'b0, 1'b0, sampled);
            rx[63-i] = sampled;
        end
        one_cycle(1'b0, 1'b0, 1'b1, 1'b0, 1'b0, 1'b0, sampled);
        if (!response_crc_ok(rx) || rx[47:46] !== 2'b10 || !rx[42] || !rx[45] || rx[15:8] !== 8'h34)
            $fatal(1, "mid-frame volatile snapshot invariance failed: %h", rx);

        // 9. Mid-frame lease timeout -> response abort + inverted CRC + safe state
        begin_frame();
        aborted_rx = 64'h0;
        for (i = 0; i < 64; i = i + 1) begin
            if (i == 20)
                one_cycle(1'b0, 1'b0, 1'b0, 1'b0, 1'b1, 1'b0, sampled);
            one_cycle(1'b0, 1'b1, 1'b0, tx[63-i], 1'b0, 1'b0, sampled);
            aborted_rx[63-i] = sampled;
        end
        one_cycle(1'b0, 1'b0, 1'b1, 1'b0, 1'b0, 1'b0, sampled);
        repeat (2) begin
            @(posedge clk); #1; check_equiv("post_abort");
        end
        if (response_crc_ok(aborted_rx))
            $fatal(1, "aborted response unexpectedly validated: %h", aborted_rx);
        if (g07_output_enabled || g07_lease_active || !g07_lease_expired_sticky)
            $fatal(1, "timeout safe state failed");

        // 10. Coincident timeout + frame_end (timer-first, accepted-command-second)
        tx = command_frame(8'hA5, 8'h0C, 8'h01, 8'hCC, 8'h80, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b1, 1'b1, 1'b0, rx);
        if (g07_ack_sequence !== 8'h0C || !g07_output_enabled ||
            g07_accepted_gpio !== 8'hCC || g07_accepted_pwm !== 8'h80 || g07_pwm_busy)
            $fatal(1, "coincident timeout/frame_end failed");

        // 11. Explicit output disable (flags=0x00)
        tx = command_frame(8'hA5, 8'h0D, 8'h00, 8'hFF, 8'hFF, 8'h02, 8'h00);
        send_transaction(tx, 64, 1'b0, 1'b0, 1'b0, rx);
        if (g07_ack_sequence !== 8'h0D || g07_output_enabled || g07_lease_active ||
            g07_accepted_gpio !== 8'h00 || g07_accepted_pwm !== 8'h00)
            $fatal(1, "explicit disable failed");

        // 12. Flip every individual command bit and check fail-closed behavior
        // on both end-of-frame conventions, including the last CRC sample.
        saved_ack = g07_ack_sequence;
        tx = command_frame(8'hA5,8'hC5,8'h03,8'hA6,8'hE9,8'h02,8'h00);
        for (k=0; k<64; k=k+1) begin
            corrupt = tx ^ (64'd1 << k);
            send_transaction(corrupt,64,k[0],1'b0,1'b0,rx);
            if (g07_ack_sequence !== saved_ack || !g07_comm_error_sticky ||
                g07_output_enabled || g07_pwm_output_gate)
                $fatal(1, "single-bit corruption accepted (bit %0d)",k);
        end

        // 13. Independently target each reserved/magic/version bit, repair the
        // CRC, and confirm structural checking alone still rejects the frame.
        for (k=8; k<64; k=k+1) begin
            if ((k>=56) || (k>=42 && k<=47) || (k>=8 && k<=23)) begin
                corrupt = tx ^ (64'd1 << k);
                corrupt[7:0] = crc8_56(corrupt[63:8]);
                send_transaction(corrupt,64,k[0],1'b0,1'b0,rx);
                if (g07_ack_sequence !== saved_ack || g07_output_enabled ||
                    g07_pwm_output_gate)
                    $fatal(1, "bad structure committed with valid CRC (bit %0d)",k);
            end
        end

        // 14. Sweep frame sizes around the 64-bit limit, including samples far
        // past overflow latch saturation. The correct frame still succeeds.
        for (n=61;n<=70;n=n+1) begin
            if (n!=64) begin
                send_transaction(tx,n,n[0],1'b0,1'b0,rx);
                if (g07_ack_sequence !== saved_ack || g07_output_enabled)
                    $fatal(1,"bad frame size %0d committed",n);
            end
        end
        send_transaction(tx,64,1'b1,1'b0,1'b0,rx);
        if (g07_ack_sequence!==8'hC5 || !g07_output_enabled ||
            g07_accepted_gpio!==8'hA6 || g07_accepted_pwm!==8'hE9)
            $fatal(1,"recovery after invalid stream failed");

        // 15. Deterministic varied payloads, edge priorities, and live snapshots.
        for (k=0;k<128;k=k+1) begin
            prng = prng ^ (prng << 13);
            prng = prng ^ (prng >> 17);
            prng = prng ^ (prng << 5);
            adc_result = prng[25:16];
            adc_valid = prng[26];
            tx = command_frame(8'hA5,k[7:0],{6'b0,prng[25:24]},
                               prng[23:16],prng[15:8],8'h02,8'h00);
            send_transaction(tx,64,prng[0],prng[1]&&prng[0],prng[2]&&prng[0],rx);
            if (!response_crc_ok(rx))
                $fatal(1,"clean frame response lost integrity (%0d)",k);
        end

        $display("G07 dual-instance engine equivalence & regression: PASS (%0d cycle/edge checks)", cycle_checks);
        $finish;
    end
endmodule
