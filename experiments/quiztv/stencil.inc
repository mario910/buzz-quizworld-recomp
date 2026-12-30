/* NV4097 stencil state for Quiz TV's reflection and UI mask passes.
 * The pinned decoder exposes one u32 mask field. Its low byte is the
 * comparison mask and the next byte is the write mask in this build. */
static u32 tv_stencil_op(u32 op)
{
    switch (op) {
    case 0: return D3D12_STENCIL_OP_ZERO;
    case 0x1e01: return D3D12_STENCIL_OP_REPLACE;
    case 0x1e02: return D3D12_STENCIL_OP_INCR_SAT;
    case 0x1e03: return D3D12_STENCIL_OP_DECR_SAT;
    case 0x150a: return D3D12_STENCIL_OP_INVERT;
    case 0x8507: return D3D12_STENCIL_OP_INCR;
    case 0x8508: return D3D12_STENCIL_OP_DECR;
    default: return D3D12_STENCIL_OP_KEEP;
    }
}

static u32 tv_stencil_key(const rsx_state* s)
{
    if (!s->stencil_test_enable) return 0;
    return (s->stencil_mask & 0xffffu) | (((s->stencil_func & 7u)+1u)<<16)
        | (tv_stencil_op(s->stencil_op_fail)<<20)
        | (tv_stencil_op(s->stencil_op_zfail)<<24)
        | (tv_stencil_op(s->stencil_op_zpass)<<28);
}

static void tv_set_stencil(D3D12_DEPTH_STENCIL_DESC* d, u32 key)
{
    d->StencilEnable = key != 0;
    if (!key) return;
    d->StencilReadMask = (UINT8)key;
    d->StencilWriteMask = (UINT8)(key>>8);
    d->FrontFace.StencilFunc = (D3D12_COMPARISON_FUNC)((key>>16)&15);
    d->FrontFace.StencilFailOp = (D3D12_STENCIL_OP)((key>>20)&15);
    d->FrontFace.StencilDepthFailOp = (D3D12_STENCIL_OP)((key>>24)&15);
    d->FrontFace.StencilPassOp = (D3D12_STENCIL_OP)(key>>28);
    d->BackFace = d->FrontFace;
}
