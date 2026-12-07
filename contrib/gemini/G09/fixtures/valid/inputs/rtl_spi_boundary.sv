// G09 Fixture: Reference RTL boundary input
module q35_r3_spi_boundary_fixture (
    input  wire clk,
    input  wire sck,
    input  wire mosi,
    output wire valid
);
    assign valid = clk & sck & mosi;
endmodule
