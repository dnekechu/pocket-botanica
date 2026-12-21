.include "hdr.asm"

; The art data is split into one section per asset: wla sections cannot span
; ROM banks, and the title (26.5 KB) + windowsill (25 KB) pictures together
; exceed one 32 KB bank. Separate named sections let wlalink place each in
; its own bank (see the "No room for section .rodata1" linker error that
; motivated this split). Each section is closed with .ends before the next
; .section opens.

.section ".rodata_ws" superfree
.include "res/windowsill_data.as"
.ends

.section ".rodata_title" superfree
.include "res/title_bg_data.as"
.ends

.section ".rodata_misc" superfree
.include "res/succulent_01_data.as"
.include "res/water_objs_data.as"
.include "res/forest_objs_data.as"
.include "res/clearcut_banner_data.as"
.include "res/goodnight_banner_data.as"
.ends

.section ".rodata_forest" superfree
.include "res/forest_clearing_data.as"
.ends

.section ".rodata_sleep" superfree
.include "res/sleep_cabin_data.as"
.ends

.section ".rodata_basement" superfree
.include "res/basement_bg_data.as"
.ends

.section ".rodata_catalog" superfree
.include "res/catalog_bg_data.as"
.ends

.section ".rodata_office" superfree
.include "res/office_bg_data.as"
.ends

.section ".rodata_patio" superfree
.include "res/patio_bg_data.as"
.ends

.section ".rodata_greenhouse" superfree
.include "res/greenhouse_bg_data.as"
.ends

; 32x32 plant sheet is 16 KB - its own bank (was in .rodata_misc until
; the 16px -> 32px upscale overflowed bank 0).
.section ".rodata_plants" superfree
.include "res/plant_stages_data.as"
.ends