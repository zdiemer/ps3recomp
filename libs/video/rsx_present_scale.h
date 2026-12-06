/* Presentation scaling: the final image goes into a scanout-sized texture at
 * a destination rectangle (aspect-preserving fit, or the whole output when
 * stretching), with black outside it. The copy into the swap-chain backbuffer
 * stays a plain CopyResource; backbuffers cannot be UAVs. */
#ifndef RSX_PRESENT_SCALE_H
#define RSX_PRESENT_SCALE_H
#include "rsx_present_rect.h"
typedef struct {
    ID3D12RootSignature* root;
    ID3D12PipelineState* pipeline;
    ID3D12DescriptorHeap* heap;
    ID3D12Resource* output;
    UINT step, width, height;
} rsx_present_scale;

static void rsx_present_scale_destroy(rsx_present_scale* p)
{
    if (p->output) p->output->lpVtbl->Release(p->output);
    if (p->heap) p->heap->lpVtbl->Release(p->heap);
    if (p->pipeline) p->pipeline->lpVtbl->Release(p->pipeline);
    if (p->root) p->root->lpVtbl->Release(p->root);
    memset(p, 0, sizeof(*p));
}

static int rsx_present_scale_pipeline(rsx_present_scale* p, ID3D12Device* dev)
{
    static const char shader[] =
        "Texture2D<float4> src:register(t0); RWTexture2D<float4> dst:register(u0);\n"
        "SamplerState linearClamp:register(s0);\n"
        "cbuffer Area:register(b0) { float4 rect; };\n"
        "[numthreads(8,8,1)] void main(uint3 id:SV_DispatchThreadID) {\n"
        " uint w,h; dst.GetDimensions(w,h); if(id.x>=w || id.y>=h) return;\n"
        " float2 p=float2(id.xy)+0.5;\n"
        " if(p.x<rect.x || p.y<rect.y || p.x>=rect.x+rect.z || p.y>=rect.y+rect.w) {\n"
        "   dst[id.xy]=float4(0,0,0,1); return;\n"
        " }\n"
        " dst[id.xy]=src.SampleLevel(linearClamp,(p-rect.xy)/rect.zw,0);\n"
        "}\n";
    ID3DBlob *code = NULL, *errors = NULL, *signature = NULL;
    HRESULT hr = D3DCompile(shader, sizeof(shader) - 1, "present-scale", NULL, NULL, "main", "cs_5_0",
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr))
        fprintf(stderr, "[display] present scale shader: %s\n",
                errors ? (const char*)errors->lpVtbl->GetBufferPointer(errors) : "compile failed");
    if (errors) errors->lpVtbl->Release(errors);
    if (FAILED(hr)) return -1;
    D3D12_DESCRIPTOR_RANGE ranges[2] = {{0}};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; ranges[0].NumDescriptors = 1;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV; ranges[1].NumDescriptors = 1;
    ranges[1].OffsetInDescriptorsFromTableStart = 1;
    D3D12_ROOT_PARAMETER params[2] = {{0}};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[0].DescriptorTable.NumDescriptorRanges = 2; params[0].DescriptorTable.pDescriptorRanges = ranges;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants.Num32BitValues = 4;
    D3D12_STATIC_SAMPLER_DESC sampler = {0};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxLOD = D3D12_FLOAT32_MAX; sampler.MaxAnisotropy = 1;
    D3D12_ROOT_SIGNATURE_DESC root = {0};
    root.NumParameters = 2; root.pParameters = params; root.NumStaticSamplers = 1; root.pStaticSamplers = &sampler;
    hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &signature, NULL);
    if (SUCCEEDED(hr)) {
        hr = dev->lpVtbl->CreateRootSignature(dev, 0, signature->lpVtbl->GetBufferPointer(signature),
            signature->lpVtbl->GetBufferSize(signature), &IID_ID3D12RootSignature, (void**)&p->root);
        signature->lpVtbl->Release(signature);
    }
    if (SUCCEEDED(hr)) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {0}; pipeline.pRootSignature = p->root;
        pipeline.CS.pShaderBytecode = code->lpVtbl->GetBufferPointer(code);
        pipeline.CS.BytecodeLength = code->lpVtbl->GetBufferSize(code);
        hr = dev->lpVtbl->CreateComputePipelineState(dev, &pipeline, &IID_ID3D12PipelineState, (void**)&p->pipeline);
    }
    code->lpVtbl->Release(code);
    if (SUCCEEDED(hr)) {
        D3D12_DESCRIPTOR_HEAP_DESC hd = {0}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors = 2; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = dev->lpVtbl->CreateDescriptorHeap(dev, &hd, &IID_ID3D12DescriptorHeap, (void**)&p->heap);
        if (SUCCEEDED(hr)) p->step = dev->lpVtbl->GetDescriptorHandleIncrementSize(dev, hd.Type);
    }
    if (FAILED(hr)) {
        fprintf(stderr, "[display] present scale setup failed hr=0x%08lX\n", (unsigned long)hr);
        rsx_present_scale_destroy(p);
        return -1;
    }
    return 0;
}

/* (Re)create the output at the scanout size. The caller has fenced earlier
 * uses of the old texture. */
static int rsx_present_scale_size(rsx_present_scale* p, ID3D12Device* dev, UINT w, UINT h)
{
    if (!p->pipeline && rsx_present_scale_pipeline(p, dev) != 0) return -1;
    if (p->output && p->width == w && p->height == h) return 0;
    if (p->output) { p->output->lpVtbl->Release(p->output); p->output = NULL; }
    D3D12_HEAP_PROPERTIES hp = {0}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd = {0}; rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = w; rd.Height = h; rd.DepthOrArraySize = 1; rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    HRESULT hr = dev->lpVtbl->CreateCommittedResource(dev, &hp, D3D12_HEAP_FLAG_NONE, &rd,
        D3D12_RESOURCE_STATE_COPY_SOURCE, NULL, &IID_ID3D12Resource, (void**)&p->output);
    if (FAILED(hr)) {
        fprintf(stderr, "[display] present scale output %ux%u failed hr=0x%08lX\n", w, h, (unsigned long)hr);
        p->width = p->height = 0;
        return -1;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu;
    p->heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(p->heap, &cpu); cpu.ptr += p->step;
    dev->lpVtbl->CreateUnorderedAccessView(dev, p->output, NULL, NULL, cpu);
    p->width = w; p->height = h;
    return 0;
}

/* Scale `source` (in source_state) into the output at `rect`. Leaves source in
 * source_state and the output in COPY_SOURCE. The renderer waits for its
 * present fence before the next frame rewrites this private descriptor table. */
static ID3D12Resource* rsx_present_scale_run(rsx_present_scale* p, ID3D12Device* dev,
    ID3D12GraphicsCommandList* list, ID3D12Resource* source, D3D12_RESOURCE_STATES source_state,
    const uint32_t rect[4])
{
    D3D12_CPU_DESCRIPTOR_HANDLE cpu; D3D12_GPU_DESCRIPTOR_HANDLE gpu;
    p->heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(p->heap, &cpu);
    p->heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(p->heap, &gpu);
    dev->lpVtbl->CreateShaderResourceView(dev, source, NULL, cpu);
    D3D12_RESOURCE_BARRIER bars[2] = {{0}};
    for (unsigned i = 0; i < 2; ++i) {
        bars[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        bars[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    }
    bars[0].Transition.pResource = source; bars[0].Transition.StateBefore = source_state;
    bars[0].Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    bars[1].Transition.pResource = p->output; bars[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    bars[1].Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    list->lpVtbl->ResourceBarrier(list, 2, bars);
    list->lpVtbl->SetDescriptorHeaps(list, 1, &p->heap);
    list->lpVtbl->SetComputeRootSignature(list, p->root);
    list->lpVtbl->SetPipelineState(list, p->pipeline);
    list->lpVtbl->SetComputeRootDescriptorTable(list, 0, gpu);
    const float area[4] = {(float)rect[0], (float)rect[1], (float)rect[2], (float)rect[3]};
    list->lpVtbl->SetComputeRoot32BitConstants(list, 1, 4, area, 0);
    list->lpVtbl->Dispatch(list, (p->width + 7) / 8, (p->height + 7) / 8, 1);
    for (unsigned i = 0; i < 2; ++i) {
        const D3D12_RESOURCE_STATES after = bars[i].Transition.StateAfter;
        bars[i].Transition.StateAfter = bars[i].Transition.StateBefore;
        bars[i].Transition.StateBefore = after;
    }
    list->lpVtbl->ResourceBarrier(list, 2, bars);
    return p->output;
}
#endif
