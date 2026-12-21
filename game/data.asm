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

; 32x32 plant sheets: 64 tiles per sprite (hardware row stride 16),
; so each 16-sprite half is exactly 32 KB - one bank each. The .pic
; is included directly (not via the gfx4snes _data.as, whose .pal
; would push the section 32 bytes over the bank); palettes get
; their own tiny sections.
.section ".rodata_plants_a" superfree
plant_stages_a_til:
.incbin "res/plant_stages_a.pic"
plant_stages_a_tilend:
.ends

.section ".rodata_plants_a_pal" superfree
plant_stages_a_pal:
.incbin "res/plant_stages_a.pal"
plant_stages_a_palend:
.ends

.section ".rodata_plants_b" superfree
plant_stages_b_til:
.incbin "res/plant_stages_b.pic"
plant_stages_b_tilend:
.ends

.section ".rodata_plants_b_pal" superfree
plant_stages_b_pal:
.incbin "res/plant_stages_b.pal"
plant_stages_b_palend:
.ends