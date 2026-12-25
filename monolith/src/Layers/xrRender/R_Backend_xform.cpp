#include "stdafx.h"
#pragma hdrstop

#include "r_backend_xform.h"

// Kilometres away from the middle of the world a place is rounded to half a millimetre, and hands so near the eyes
// tremble by a point or two. For near things the way from the eyes is counted, not the place in the world.
void R_xforms::world_view()
{
	m_wv.mul_43(m_v, m_w);
	if (!m_from_eye) return;
	Fvector way;
	way.sub(m_w.c, Device.vCameraPosition);
	if (way.square_magnitude() > 9.f) return;
	way.add(m_fine);
	m_v.transform_dir(m_wv.c, way);
}

void R_xforms::set_W(const Fmatrix& m)
{
	m_w.set(m);
	// player_hud leaves the lost part in the unused column
	m_fine.set(m._14_, m._24_, m._34_);
	if (!(_abs(m_fine.x) < .001f && _abs(m_fine.y) < .001f && _abs(m_fine.z) < .001f)) m_fine.set(0, 0, 0);
	m_w._14_ = m_w._24_ = m_w._34_ = 0;
	world_view();
	m_wvp.mul(m_p, m_wv);
	if (c_w) RCache.set_c(c_w, m_w);
	if (c_wv) RCache.set_c(c_wv, m_wv);
	if (c_wvp) RCache.set_c(c_wvp, m_wvp);
	m_bInvWValid = false;
	if (c_invw) apply_invw();
	RCache.set_xform(D3DTS_WORLD, m_w);
}

void R_xforms::set_V(const Fmatrix& m)
{
	m_v.set(m);
	m_from_eye = !memcmp(&m, &Device.mView, sizeof(Fmatrix));
	if (m_from_eye)
	{
		Fvector eye;
		m.transform_tiny(eye, Device.vCameraPosition);
		m_from_eye = eye.square_magnitude() < .0001f;
	}
	world_view();
	m_vp.mul(m_p, m_v);
	m_wvp.mul(m_p, m_wv);
	if (c_v) RCache.set_c(c_v, m_v);
	if (c_vp) RCache.set_c(c_vp, m_vp);
	if (c_wv) RCache.set_c(c_wv, m_wv);
	if (c_wvp) RCache.set_c(c_wvp, m_wvp);
	RCache.set_xform(D3DTS_VIEW, m);
}

void R_xforms::set_P(const Fmatrix& m)
{
	m_p.set(m);
	m_vp.mul(m_p, m_v);
	m_wvp.mul(m_p, m_wv);
	if (c_p) RCache.set_c(c_p, m_p);
	if (c_vp) RCache.set_c(c_vp, m_vp);
	if (c_wvp) RCache.set_c(c_wvp, m_wvp);
	// always setup projection - D3D relies on it to work correctly :(
	RCache.set_xform(D3DTS_PROJECTION, m);
}

void R_xforms::set_W_prev(const Fmatrix& m)
{
	m_w_prev.set(m);
	m_wv_prev.mul_43(m_v_prev, m_w_prev);
	m_wvp_prev.mul(m_p_prev, m_wv_prev);

	if (c_w_prev)		RCache.set_c(c_w_prev, m_w_prev);
	if (c_wv_prev)		RCache.set_c(c_wv_prev, m_wv_prev);
	if (c_wvp_prev)		RCache.set_c(c_wvp_prev, m_wvp_prev);
}
void R_xforms::set_V_prev(const Fmatrix& m)
{
	m_v_prev.set(m);
	m_wv_prev.mul_43(m_v_prev, m_w_prev);
	m_vp_prev.mul(m_p_prev, m_v_prev);
	m_wvp_prev.mul(m_p_prev, m_wv_prev);

	if (c_v_prev)		RCache.set_c(c_v_prev, m_v_prev);
	if (c_vp_prev)		RCache.set_c(c_vp_prev, m_vp_prev);
	if (c_wv_prev)		RCache.set_c(c_wv_prev, m_wv_prev);
	if (c_wvp_prev)		RCache.set_c(c_wvp_prev, m_wvp_prev);
}
void R_xforms::set_P_prev(const Fmatrix& m)
{
	m_p_prev.set(m);
	m_vp_prev.mul(m_p_prev, m_v_prev);
	m_wvp_prev.mul(m_p_prev, m_wv_prev);
	if (c_p_prev)		RCache.set_c(c_p_prev, m_p_prev);
	if (c_vp_prev)		RCache.set_c(c_vp_prev, m_vp_prev);
	if (c_wvp_prev)		RCache.set_c(c_wvp_prev, m_wvp_prev);
}

void R_xforms::apply_invw()
{
	VERIFY(c_invw);

	if (!m_bInvWValid)
	{
		m_invw.invert_b(m_w);
		m_bInvWValid = true;
	}

	RCache.set_c(c_invw, m_invw);
}

void R_xforms::unmap()
{
	c_w = NULL;
	c_invw = NULL;
	c_v = NULL;
	c_p = NULL;
	c_wv = NULL;
	c_vp = NULL;
	c_wvp = NULL;

	c_w_prev = NULL;
	c_v_prev = NULL;
	c_p_prev = NULL;
	c_wv_prev = NULL;
	c_vp_prev = NULL;
	c_wvp_prev = NULL;
}

R_xforms::R_xforms()
{
	unmap();
	m_w.identity();
	m_invw.identity();
	m_v.identity();
	m_p.identity();
	m_wv.identity();
	m_vp.identity();
	m_wvp.identity();

	m_w_prev.identity();
	m_v_prev.identity();
	m_p_prev.identity();
	m_wv_prev.identity();
	m_vp_prev.identity();
	m_wvp_prev.identity();

	m_bInvWValid = true;
}
