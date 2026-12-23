#pragma once

// The renderer remembers what it has set, so whoever draws past it puts everything back.
struct GammaKeepState
{
	static constexpr u32 Views = 6, Samplers = 3;
	ID3D11VertexShader* vs = nullptr;
	ID3D11PixelShader* ps = nullptr;
	ID3D11GeometryShader* gs = nullptr;
	ID3D11HullShader* hs = nullptr;
	ID3D11DomainShader* ds = nullptr;
	ID3D11InputLayout* layout = nullptr;
	ID3D11Buffer *vb = nullptr, *pb = nullptr;
	ID3D11ShaderResourceView *vviews[Views] = {}, *pviews[Views] = {};
	ID3D11SamplerState *vsamplers[Samplers] = {}, *psamplers[Samplers] = {};
	ID3D11BlendState* blend = nullptr;
	ID3D11DepthStencilState* depth = nullptr;
	ID3D11RasterizerState* raster = nullptr;
	float factor[4];
	u32 mask, ref;
	D3D11_PRIMITIVE_TOPOLOGY topology;

	GammaKeepState()
	{
		RCache.ApplyRTandZB(); // the engine puts off a new target until its own next draw
		auto* x = HW.pContext;
		x->VSGetShader(&vs, nullptr, nullptr);
		x->PSGetShader(&ps, nullptr, nullptr);
		x->GSGetShader(&gs, nullptr, nullptr);
		x->HSGetShader(&hs, nullptr, nullptr);
		x->DSGetShader(&ds, nullptr, nullptr);
		x->IAGetInputLayout(&layout);
		x->IAGetPrimitiveTopology(&topology);
		x->VSGetConstantBuffers(0, 1, &vb);
		x->PSGetConstantBuffers(0, 1, &pb);
		x->VSGetShaderResources(0, Views, vviews);
		x->PSGetShaderResources(0, Views, pviews);
		x->VSGetSamplers(0, Samplers, vsamplers);
		x->PSGetSamplers(0, Samplers, psamplers);
		x->OMGetBlendState(&blend, factor, &mask);
		x->OMGetDepthStencilState(&depth, &ref);
		x->RSGetState(&raster);
		x->GSSetShader(nullptr, nullptr, 0);
		x->HSSetShader(nullptr, nullptr, 0);
		x->DSSetShader(nullptr, nullptr, 0);
		x->IASetInputLayout(nullptr);
	}
	~GammaKeepState()
	{
		auto* x = HW.pContext;
		x->VSSetShader(vs, nullptr, 0);
		x->PSSetShader(ps, nullptr, 0);
		x->GSSetShader(gs, nullptr, 0);
		x->HSSetShader(hs, nullptr, 0);
		x->DSSetShader(ds, nullptr, 0);
		x->IASetInputLayout(layout);
		x->IASetPrimitiveTopology(topology);
		x->VSSetConstantBuffers(0, 1, &vb);
		x->PSSetConstantBuffers(0, 1, &pb);
		x->VSSetShaderResources(0, Views, vviews);
		x->PSSetShaderResources(0, Views, pviews);
		x->VSSetSamplers(0, Samplers, vsamplers);
		x->PSSetSamplers(0, Samplers, psamplers);
		x->OMSetBlendState(blend, factor, mask);
		x->OMSetDepthStencilState(depth, ref);
		x->RSSetState(raster);
		_RELEASE(vs);
		_RELEASE(ps);
		_RELEASE(gs);
		_RELEASE(hs);
		_RELEASE(ds);
		_RELEASE(layout);
		_RELEASE(vb);
		_RELEASE(pb);
		for (auto& v : vviews) _RELEASE(v);
		for (auto& v : pviews) _RELEASE(v);
		for (auto& s : vsamplers) _RELEASE(s);
		for (auto& s : psamplers) _RELEASE(s);
		_RELEASE(blend);
		_RELEASE(depth);
		_RELEASE(raster);
	}
};
