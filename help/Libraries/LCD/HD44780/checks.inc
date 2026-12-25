.assert (LCD_WIDTH==4) | (LCD_WIDTH==8), error, "LCD_WIDTH must be 4 or 8"
.assert (LCD_CLOCK_KHZ>=1) & (LCD_CLOCK_KHZ<=16000), error, "LCD clock must be 1..16000 kHz"
.assert (LCD_COLS>=1) & (LCD_COLS<=40), error, "LCD columns must be 1..40"
.assert (LCD_ROWS==1) | (LCD_ROWS==2) | (LCD_ROWS==4), error, "LCD rows must be 1, 2 or 4"
.assert (LCD_ROWS!=4) | (LCD_COLS<=20), error, "Four rows require at most 20 columns"
.assert (LCD_START_MODE>=0) & (LCD_START_MODE<=2), error, "LCD mode must be 0, 1 or 2"
.assert (LCD_POLL==0) | (LCD_POLL==1), error, "LCD_POLL must be 0 or 1"
.assert (LCD_POLL==0) | (LCD_RW!=0), error, "Busy polling requires R/W wiring"
.assert (LCD_ZP>=0) & (LCD_ZP+12<=$100), error, "LCD zero-page workspace wraps"
.assert (LCD_RS>0) & (LCD_RS<=128) & ((LCD_RS & (LCD_RS-1))==0), error, "LCD_RS must be one bit"
.assert (LCD_E>0) & (LCD_E<=128) & ((LCD_E & (LCD_E-1))==0), error, "LCD_E must be one bit"
.assert (LCD_RW>=0) & (LCD_RW<=128) & ((LCD_RW & (LCD_RW-1))==0), error, "LCD_RW must be zero or one bit"
.assert ((LCD_RS & LCD_E)==0) & ((LCD_RS & LCD_RW)==0) & ((LCD_E & LCD_RW)==0), error, "LCD control masks overlap"
LCD_CTRL_MASK = LCD_RS | LCD_RW | LCD_E
.if LCD_WIDTH==4
    .assert (LCD_D4>0) & (LCD_D4<=128) & ((LCD_D4 & (LCD_D4-1))==0), error, "LCD_D4 must be one bit"
    .assert (LCD_D5>0) & (LCD_D5<=128) & ((LCD_D5 & (LCD_D5-1))==0), error, "LCD_D5 must be one bit"
    .assert (LCD_D6>0) & (LCD_D6<=128) & ((LCD_D6 & (LCD_D6-1))==0), error, "LCD_D6 must be one bit"
    .assert (LCD_D7>0) & (LCD_D7<=128) & ((LCD_D7 & (LCD_D7-1))==0), error, "LCD_D7 must be one bit"
    LCD_DATA_MASK = LCD_D4 | LCD_D5 | LCD_D6 | LCD_D7
    .assert LCD_DATA_MASK==LCD_D4+LCD_D5+LCD_D6+LCD_D7, error, "LCD data masks overlap"
.else
    LCD_DATA_MASK = $FF
.endif
.assert (LCD_DATA_DDR!=LCD_CTRL_DDR) | ((LCD_DATA_MASK & LCD_CTRL_MASK)==0), error, "LCD data and control pins overlap"
.assert (LCD_DATA>=0) & (LCD_DATA<=$FFFF) & (LCD_CTRL>=0) & (LCD_CTRL<=$FFFF), error, "LCD port address out of range"
.assert (LCD_DATA_DDR>=0) & (LCD_DATA_DDR<=$FFFF) & (LCD_CTRL_DDR>=0) & (LCD_CTRL_DDR<=$FFFF), error, "LCD DDR address out of range"
.assert (LCD_DATA!=LCD_DATA_DDR) & (LCD_DATA!=LCD_CTRL_DDR) & (LCD_CTRL!=LCD_DATA_DDR) & (LCD_CTRL!=LCD_CTRL_DDR), error, "LCD port aliases DDR"
.assert (LCD_DATA!=LCD_CTRL) | (LCD_DATA_DDR==LCD_CTRL_DDR), error, "Shared data/control port requires same DDR"
LCD_DATA_KEEP = $FF ^ LCD_DATA_MASK
LCD_CTRL_KEEP = $FF ^ LCD_CTRL_MASK
; One delay unit is at least 62.5 us at configured maximum clock.
LCD_DELAY_LOOPS = (LCD_CLOCK_KHZ+79)/80
.assert (LCD_DELAY_LOOPS>=1) & (LCD_DELAY_LOOPS<=255), error, "LCD delay out of range"
