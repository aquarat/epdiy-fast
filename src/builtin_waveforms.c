#include "epdiy.h"


#include "waveforms/epdiy_ED047TC1.h"

// Speed-tuned ED047TC1 variant (3-pass DU at 20-30C, 5-pass DU cold range at
// 5-15C, grayscale modes unchanged). Additive: consumers opt in by passing
// &epdiy_ED047TC1_fast to epd_hl_init(). Declared in
// waveforms/epdiy_fast_waveforms.h; generation documented in WAVEFORMS.md.
#include "waveforms/epdiy_ED047TC1_fast.h"

// Note: Alternative Waveform added by Lilygo on Oct 2021, size: 266 Kb (ED047TC1 is 37 Kb, 7 times smaller)
#include "waveforms/epdiy_ED047TC2.h"

#include "waveforms/epdiy_ED060SC4.h"
#include "waveforms/epdiy_ED060XC3.h"
#include "waveforms/epdiy_ED060SCT.h"
#include "waveforms/epdiy_ED097OC4.h"
#include "waveforms/epdiy_ED097TC2.h"
#include "waveforms/epdiy_ED133UT2.h"
