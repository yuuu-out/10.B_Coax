module key_debounce #(
    parameter CLK_FREQ_HZ      = 125_000_000,
    parameter DEBOUNCE_MS      = 20,
    parameter ACTIVE_LOW       = 1'b1,
    parameter DEBOUNCE_CNT_MAX = (CLK_FREQ_HZ / 1000) * DEBOUNCE_MS - 1
)(
    input  wire sys_clk,
    input  wire sys_rst_n,
    input  wire key_i,
    output reg  key_state_o, // 消抖后的稳定电平：1 表示按键有效按下，0 表示释放
    output wire key_press_o  // 按下瞬间单周期脉冲
);

localparam CNT_WIDTH = (DEBOUNCE_CNT_MAX < 1) ? 1 : $clog2(DEBOUNCE_CNT_MAX + 1);
localparam [0:0] IDLE_LEVEL = ACTIVE_LOW ? 1'b1 : 1'b0;

reg                  key_sync0;
reg                  key_sync1;
reg [CNT_WIDTH-1:0]  debounce_cnt;
reg                  key_state_d;

wire key_norm;

// 两级同步器消除跨时钟域/异步按键亚稳态
always @(posedge sys_clk or negedge sys_rst_n) begin
    if (!sys_rst_n) begin
        key_sync0 <= IDLE_LEVEL;
        key_sync1 <= IDLE_LEVEL;
    end
    else begin
        key_sync0 <= key_i;
        key_sync1 <= key_sync0;
    end
end

assign key_norm = ACTIVE_LOW ? ~key_sync1 : key_sync1;

// 双向电平稳定计数消抖：状态持续稳定超过 DEBOUNCE_MS 才切换输出
always @(posedge sys_clk or negedge sys_rst_n) begin
    if (!sys_rst_n) begin
        debounce_cnt <= {CNT_WIDTH{1'b0}};
        key_state_o  <= 1'b0;
    end
    else if (key_norm != key_state_o) begin
        if (debounce_cnt >= DEBOUNCE_CNT_MAX[CNT_WIDTH-1:0]) begin
            debounce_cnt <= {CNT_WIDTH{1'b0}};
            key_state_o  <= key_norm;
        end
        else begin
            debounce_cnt <= debounce_cnt + 1'b1;
        end
    end
    else begin
        debounce_cnt <= {CNT_WIDTH{1'b0}};
    end
end

// 边沿检测输出单周期按键按下标志
always @(posedge sys_clk or negedge sys_rst_n) begin
    if (!sys_rst_n) begin
        key_state_d <= 1'b0;
    end
    else begin
        key_state_d <= key_state_o;
    end
end

assign key_press_o = key_state_o & ~key_state_d;

endmodule
