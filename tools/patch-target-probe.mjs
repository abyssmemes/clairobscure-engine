// Log what each pass left in its target. See engine/GammaTargetProbe.inl.
const before=(anchor,pass,...targets)=>[anchor,s=>targets.map(rt=>'GRE_PROBE("'+pass+'",'+rt+');').join(' ')+'\n\t'+s];
export const targetProbes=[
  [/void\s+CRenderTarget::phase_combine\s*\(\)/,s=>'#include "GammaTargetProbe.inl"\n'+s],
  before(/\/\/ low\/hi RTs/,'lighting','rt_Position','rt_Color','rt_Accumulator'),
  before(/phase_bloom\s*\( \);/,'scene','rt_Generic_0','rt_Generic_1'),
  before(/\/\/FXAA/,'before-aa','rt_Generic_0'),
  before(/\/\/ Vignette effect/,'after-aa','rt_Generic_0'),
  before(/\/\/Hud Effects, Hud Mask, Nightvision/,'post','rt_Generic_0'),
  before(/\/\/ Combine everything \+ perform AA/,'before-combine','rt_Generic_0','rt_Bloom_1'),
  before(/\/\/\s*PP-if required/,'combine','rt_Color','rt_LUM_pool[gpu_id*2+0]','rt_LUM_pool[gpu_id*2+1]'),
  [/\/\/\s*Re-adapt luminance/,s=>'GammaTargetProbe::state(param_color_base,param_color_gray,param_color_add,param_gray,param_noise,param_color_map_influence);\n\tGammaTargetProbe::bound("final","screen",HW.pBaseRT);\n\t'+s]
];
