/*
                  Linker File for Renesas FSP
*/

INCLUDE memory_regions.ld
INCLUDE fsp_gen.ld

ASSERT(__ddsc_SDRAM_END <= 0x69000000,
       "SDRAM physical capacity exceeded")
ASSERT(__ddsc_OSPI0_CS0_END <= 0x82000000,
       "OSPI0 CS0 physical capacity exceeded")
