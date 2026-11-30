module pulse_gen #(
    parameter PULSE_WIDTH_CNT  = 1,       // 脉冲宽度（125MHz 时钟周期数：1=8ns，10=80ns，需 < PULSE_PERIOD_CNT）
    parameter PULSE_PERIOD_CNT = 125_000  // 按住期间重复周期（125MHz 下 125_000=1ms / 1kHz）
)(
    input  wire clk_125m,
    input  wire rst_n,
    input  wire key_en,   // 高有效触发使能（按住期间周期性发脉冲）
    output reg  pulse_o
);

localparam CNT_WIDTH = (PULSE_PERIOD_CNT <= 2) ? 2 : $clog2(PULSE_PERIOD_CNT);

reg [CNT_WIDTH-1:0] period_cnt;

// 按住触发期间：每周期前 PULSE_WIDTH_CNT 个 125MHz 时钟周期输出高电平，其余周期保持低电平
always @(posedge clk_125m or negedge rst_n) begin
    if (!rst_n) begin
        period_cnt <= {CNT_WIDTH{1'b0}};
        pulse_o    <= 1'b0;
    end
    else if (key_en || (period_cnt > {CNT_WIDTH{1'b0}} && period_cnt < PULSE_WIDTH_CNT)) begin
        if (period_cnt < PULSE_WIDTH_CNT) begin
            pulse_o <= 1'b1;
        end
        else begin
            pulse_o <= 1'b0;
        end

        if (!key_en && (period_cnt + 1 >= PULSE_WIDTH_CNT)) begin
            period_cnt <= {CNT_WIDTH{1'b0}};
        end
        else if (period_cnt >= PULSE_PERIOD_CNT - 1) begin
            period_cnt <= {CNT_WIDTH{1'b0}};
        end
        else begin
            period_cnt <= period_cnt + 1'b1;
        end
    end
    else begin
        pulse_o    <= 1'b0;
        period_cnt <= {CNT_WIDTH{1'b0}};
    end
end

endmodule
