#include "drape/metal/metal_states.hpp"

#include "base/assert.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace dp
{
namespace metal
{
namespace
{
// Sampler package.
uint8_t constexpr kWrapSModeByte = 3;
uint8_t constexpr kWrapTModeByte = 2;
uint8_t constexpr kMagFilterByte = 1;
uint8_t constexpr kMinFilterByte = 0;

template <typename T>
void SetStateByte(T & state, uint8_t value, uint8_t byteNumber)
{
  auto const shift = byteNumber * 8;
  auto const mask = ~(static_cast<T>(0xFF) << shift);
  state = (state & mask) | (static_cast<T>(value) << shift);
}

template <typename T>
uint8_t GetStateByte(T & state, uint8_t byteNumber)
{
  return static_cast<uint8_t>((state >> byteNumber * 8) & 0xFF);
}

MTLCompareFunction DecodeTestFunction(TestFunction function)
{
  switch (function)
  {
  case TestFunction::Never: return MTLCompareFunctionNever;
  case TestFunction::Less: return MTLCompareFunctionLess;
  case TestFunction::Equal: return MTLCompareFunctionEqual;
  case TestFunction::LessOrEqual: return MTLCompareFunctionLessEqual;
  case TestFunction::Greater: return MTLCompareFunctionGreater;
  case TestFunction::NotEqual: return MTLCompareFunctionNotEqual;
  case TestFunction::GreaterOrEqual: return MTLCompareFunctionGreaterEqual;
  case TestFunction::Always: return MTLCompareFunctionAlways;
  }
  ASSERT(false, ());
}

MTLStencilOperation DecodeStencilAction(StencilAction action)
{
  switch (action)
  {
  case StencilAction::Keep: return MTLStencilOperationKeep;
  case StencilAction::Zero: return MTLStencilOperationZero;
  case StencilAction::Replace: return MTLStencilOperationReplace;
  case StencilAction::Increment: return MTLStencilOperationIncrementClamp;
  case StencilAction::IncrementWrap: return MTLStencilOperationIncrementWrap;
  case StencilAction::Decrement: return MTLStencilOperationDecrementClamp;
  case StencilAction::DecrementWrap: return MTLStencilOperationDecrementWrap;
  case StencilAction::Invert: return MTLStencilOperationInvert;
  }
  ASSERT(false, ());
}

MTLSamplerMinMagFilter DecodeTextureFilter(uint8_t textureFilterByte)
{
  switch (static_cast<TextureFilter>(textureFilterByte))
  {
  case TextureFilter::Nearest: return MTLSamplerMinMagFilterNearest;
  case TextureFilter::Linear: return MTLSamplerMinMagFilterLinear;
  }
  ASSERT(false, ());
}

MTLSamplerAddressMode DecodeTextureWrapping(uint8_t textureWrappingByte)
{
  switch (static_cast<TextureWrapping>(textureWrappingByte))
  {
  case TextureWrapping::ClampToEdge: return MTLSamplerAddressModeClampToEdge;
  case TextureWrapping::Repeat: return MTLSamplerAddressModeRepeat;
  }
  ASSERT(false, ());
}

bool IsStencilFormat(MTLPixelFormat format)
{
  return format == MTLPixelFormatDepth32Float_Stencil8 || format == MTLPixelFormatStencil8 ||
         format == MTLPixelFormatX32_Stencil8;
}
}  // namespace

id<MTLDepthStencilState> MetalStates::GetDepthStencilState(id<MTLDevice> device, DepthStencilKey const & key)
{
  auto const it = m_depthStencilCache.find(key);
  if (it != m_depthStencilCache.end())
    return it->second;

  MTLDepthStencilDescriptor * desc = [[MTLDepthStencilDescriptor alloc] init];
  desc.depthWriteEnabled = key.m_depthEnabled;
  desc.depthCompareFunction = key.m_depthEnabled ? DecodeTestFunction(key.m_depthFunction) : MTLCompareFunctionAlways;
  if (key.m_stencilEnabled)
  {
    auto const makeStencil = [](DepthStencilKey::Stencil const & stencil)
    {
      MTLStencilDescriptor * face = [[MTLStencilDescriptor alloc] init];
      face.stencilCompareFunction = DecodeTestFunction(stencil.m_function);
      face.stencilFailureOperation = DecodeStencilAction(stencil.m_fail);
      face.depthFailureOperation = DecodeStencilAction(stencil.m_depthFail);
      face.depthStencilPassOperation = DecodeStencilAction(stencil.m_pass);
      return face;
    };
    desc.frontFaceStencil = makeStencil(key.Front());
    desc.backFaceStencil = makeStencil(key.Back());
  }
  id<MTLDepthStencilState> depthState = [device newDepthStencilStateWithDescriptor:desc];
  CHECK(depthState != nil, ());
  m_depthStencilCache.insert(std::make_pair(key, depthState));
  return depthState;
}

id<MTLRenderPipelineState> MetalStates::GetPipelineState(id<MTLDevice> device, PipelineKey const & key)
{
  auto const it = m_pipelineCache.find(key);
  if (it != m_pipelineCache.end())
    return it->second;

  NSError * error = nil;
  id<MTLRenderPipelineState> pipelineState = [device newRenderPipelineStateWithDescriptor:key.BuildDescriptor()
                                                                                    error:&error];
  if (pipelineState == nil || error != nil)
  {
    NSLog(@"%@", error);
    CHECK(false, ("Failed to create pipeline state."));
  }
  m_pipelineCache.insert(std::make_pair(key, pipelineState));
  return pipelineState;
}

id<MTLSamplerState> MetalStates::GetSamplerState(id<MTLDevice> device, SamplerKey const & key)
{
  auto const it = m_samplerCache.find(key);
  if (it != m_samplerCache.end())
    return it->second;

  id<MTLSamplerState> samplerState = [device newSamplerStateWithDescriptor:key.BuildDescriptor()];
  CHECK(samplerState != nil, ());
  m_samplerCache.insert(std::make_pair(key, samplerState));
  return samplerState;
}

void MetalStates::ResetPipelineStatesCache()
{
  m_pipelineCache.clear();
}

MetalStates::PipelineKey::PipelineKey(ref_ptr<GpuProgram> program, MTLPixelFormat colorFormat,
                                      MTLPixelFormat depthStencilFormat, bool blendingEnabled)
  : m_program(std::move(program))
  , m_colorFormat(colorFormat)
  , m_depthStencilFormat(depthStencilFormat)
  , m_blendingEnabled(blendingEnabled)
{}

bool MetalStates::PipelineKey::operator<(PipelineKey const & rhs) const
{
  if (m_program != rhs.m_program)
    return m_program < rhs.m_program;

  if (m_colorFormat != rhs.m_colorFormat)
    return m_colorFormat < rhs.m_colorFormat;

  if (m_depthStencilFormat != rhs.m_depthStencilFormat)
    return m_depthStencilFormat < rhs.m_depthStencilFormat;

  return m_blendingEnabled < rhs.m_blendingEnabled;
}

MTLRenderPipelineDescriptor * MetalStates::PipelineKey::BuildDescriptor() const
{
  MTLRenderPipelineDescriptor * desc = [[MTLRenderPipelineDescriptor alloc] init];
  desc.rasterSampleCount = 1;
  desc.vertexBuffers[0].mutability = MTLMutabilityImmutable;  // The first VB is always immutable.
  ref_ptr<MetalGpuProgram> metalProgram = m_program;
  desc.vertexFunction = metalProgram->GetVertexShader();
  desc.fragmentFunction = metalProgram->GetFragmentShader();
  desc.vertexDescriptor = metalProgram->GetVertexDescriptor();
  MTLRenderPipelineColorAttachmentDescriptor * colorAttachment = desc.colorAttachments[0];
  colorAttachment.pixelFormat = m_colorFormat;
  desc.depthAttachmentPixelFormat = m_depthStencilFormat;
  if (IsStencilFormat(m_depthStencilFormat))
    desc.stencilAttachmentPixelFormat = m_depthStencilFormat;
  else
    desc.stencilAttachmentPixelFormat = MTLPixelFormatInvalid;
  colorAttachment.blendingEnabled = m_blendingEnabled ? YES : NO;
  colorAttachment.rgbBlendOperation = MTLBlendOperationAdd;
  colorAttachment.alphaBlendOperation = MTLBlendOperationAdd;
  colorAttachment.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
  colorAttachment.sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
  colorAttachment.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
  colorAttachment.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
  return desc;
}

MetalStates::SamplerKey::SamplerKey(TextureFilter filter, TextureWrapping wrapSMode, TextureWrapping wrapTMode)
{
  Set(filter, wrapSMode, wrapTMode);
}

void MetalStates::SamplerKey::Set(TextureFilter filter, TextureWrapping wrapSMode, TextureWrapping wrapTMode)
{
  SetStateByte(m_sampler, static_cast<uint8_t>(filter), kMinFilterByte);
  SetStateByte(m_sampler, static_cast<uint8_t>(filter), kMagFilterByte);
  SetStateByte(m_sampler, static_cast<uint8_t>(wrapSMode), kWrapSModeByte);
  SetStateByte(m_sampler, static_cast<uint8_t>(wrapTMode), kWrapTModeByte);
}

bool MetalStates::SamplerKey::operator<(SamplerKey const & rhs) const
{
  return m_sampler < rhs.m_sampler;
}

MTLSamplerDescriptor * MetalStates::SamplerKey::BuildDescriptor() const
{
  MTLSamplerDescriptor * desc = [[MTLSamplerDescriptor alloc] init];
  desc.minFilter = DecodeTextureFilter(GetStateByte(m_sampler, kMinFilterByte));
  desc.magFilter = DecodeTextureFilter(GetStateByte(m_sampler, kMagFilterByte));
  desc.sAddressMode = DecodeTextureWrapping(GetStateByte(m_sampler, kWrapSModeByte));
  desc.tAddressMode = DecodeTextureWrapping(GetStateByte(m_sampler, kWrapTModeByte));
  return desc;
}
}  // namespace metal
}  // namespace dp
