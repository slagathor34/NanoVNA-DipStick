// build: ../../NANOVNA_F_V2/dt_fonts_x15.c -DDT_HOST_TEST -DDT_LAND
// The same PC test of the F V2's drawing code as fv2_hw_test.c, for the landscape build: the panel
// on its side, 800 x 480 to draw on, each drawing routine sending its pixels in the order that
// puts them the right way round on a panel that only fills rows of its own.
#include "fv2_hw_test.c"
