#include "Common/D3DApp.h"
#include "Common/MathHelper.h"
#include "Common/UploadBuffer.h"

using Microsoft::WRL::ComPtr;
using namespace DirectX;

struct Vertex {
  XMFLOAT3 Pos;
  XMFLOAT3 Normal;
};

struct ObjectConstants {  // константный буфер, как в шейдере
  XMFLOAT4X4 World = MathHelper::Identity4x4();
  XMFLOAT4X4 WorldInvTranspose = MathHelper::Identity4x4();
  XMFLOAT4X4 WorldViewProj = MathHelper::Identity4x4();

  XMFLOAT3 EyePosW = {0.0f, 0.0f, 0.0f};
  float SpecularPower = 32.0f;

  XMFLOAT3 LightDir = {0.0f, -1.0f, 0.0f};
  float SpecularStrength = 0.6f;

  XMFLOAT3 LightColor = {1.0f, 1.0f, 1.0f};
  float Pad0 = 0.0f;

  XMFLOAT3 AmbientColor = {0.15f, 0.15f, 0.15f};
  float Pad1 = 0.0f;
};

static std::wstring ExeDir() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  std::wstring p(path);
  return p.substr(0, p.find_last_of(L"\\/") + 1);
}

class BoxApp : public D3DApp {
 public:
  BoxApp(HINSTANCE hInstance);
  BoxApp(const BoxApp& rhs) = delete;
  BoxApp& operator=(const BoxApp& rhs) = delete;
  ~BoxApp() = default;

  virtual bool Initialize() override;

 private:
  virtual void OnResize() override;
  virtual void Update(const GameTimer& gt) override;
  virtual void Draw(const GameTimer& gt) override;

  virtual void OnMouseDown(WPARAM btnState, int x, int y) override;
  virtual void OnMouseUp(WPARAM btnState, int x, int y) override;
  virtual void OnMouseMove(WPARAM btnState, int x, int y) override;

  void BuildDescriptorHeaps();
  void BuildConstantBuffers();
  void BuildRootSignature();
  void BuildShadersAndInputLayout();
  void BuildBoxGeometry();
  void BuildPSO();

 private:
  ComPtr<ID3D12RootSignature> mRootSignature;
  ComPtr<ID3D12DescriptorHeap> mCbvHeap;

  std::unique_ptr<UploadBuffer<ObjectConstants>> mObjectCB = nullptr;

  ComPtr<ID3D12Resource> mVertexBuffer;
  ComPtr<ID3D12Resource> mIndexBuffer;
  ComPtr<ID3D12Resource> mVertexBufferUploader;
  ComPtr<ID3D12Resource> mIndexBufferUploader;
  D3D12_VERTEX_BUFFER_VIEW mVbv = {};
  D3D12_INDEX_BUFFER_VIEW mIbv = {};
  UINT mIndexCount = 0;

  ComPtr<ID3DBlob> mvsByteCode = nullptr;
  ComPtr<ID3DBlob> mpsByteCode = nullptr;

  std::vector<D3D12_INPUT_ELEMENT_DESC> mInputLayout;

  ComPtr<ID3D12PipelineState> mPSO = nullptr;

  XMFLOAT4X4 mProj = MathHelper::Identity4x4();

  float mTheta = 1.5f * XM_PI;
  float mPhi = 0.35f * XM_PI;
  float mRadius = 5.0f;
  POINT mLastMousePos = {0, 0};
};

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE prevInstance, PSTR cmdLine,
                   int showCmd) {
#if defined(DEBUG) | defined(_DEBUG)
  _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif
  try {
    BoxApp theApp(hInstance);
    if (!theApp.Initialize()) {
      return 0;
    }
    return theApp.Run();
  } catch (DxException& e) {
    MessageBox(nullptr, e.ToString().c_str(), L"HR Failed", MB_OK);
    return 0;
  }
}

BoxApp::BoxApp(HINSTANCE hInstance) : D3DApp(hInstance) {
  mMainWndCaption = L"DX12 Lab 4 - Phong";
}

bool BoxApp::Initialize() {
  if (!D3DApp::Initialize()) {
    return false;
  }

  ThrowIfFailed(mCommandList->Reset(mDirectCmdListAlloc.Get(), nullptr));

  BuildDescriptorHeaps();
  BuildConstantBuffers();
  BuildRootSignature();
  BuildShadersAndInputLayout();
  BuildBoxGeometry();
  BuildPSO();

  ThrowIfFailed(mCommandList->Close());
  ID3D12CommandList* cmdsLists[] = {mCommandList.Get()};
  mCommandQueue->ExecuteCommandLists(_countof(cmdsLists), cmdsLists);

  FlushCommandQueue();

  mVertexBufferUploader.Reset();
  mIndexBufferUploader.Reset();

  return true;
}

void BoxApp::OnResize() {
  D3DApp::OnResize();

  XMMATRIX P = XMMatrixPerspectiveFovLH(0.25f * XM_PI, AspectRatio(), 1.0f,
                                        1000.0f);  // Projection: перспектива
  XMStoreFloat4x4(&mProj, P);
}

void BoxApp::Update(const GameTimer& gt) {
  float x = mRadius * sinf(mPhi) * cosf(mTheta);
  float z = mRadius * sinf(mPhi) * sinf(mTheta);
  float y = mRadius * cosf(mPhi);

  XMVECTOR pos = XMVectorSet(x, y, z, 1.0f);
  XMVECTOR target = XMVectorZero();
  XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
  XMMATRIX view =
      XMMatrixLookAtLH(pos, target, up);  // View: камера смотрит в центр

  float t = gt.TotalTime();
  XMMATRIX world =
      XMMatrixRotationY(0.6f * t) *
      XMMatrixRotationX(0.3f * t);  // World: вращение куба от времени
  XMMATRIX proj = XMLoadFloat4x4(&mProj);
  XMMATRIX worldViewProj = world * view * proj;

  ObjectConstants c;
  XMStoreFloat4x4(&c.World,
                  XMMatrixTranspose(world));  // транспонирование для HLSL
  XMStoreFloat4x4(&c.WorldInvTranspose,
                  XMMatrixTranspose(MathHelper::InverseTranspose(world)));
  XMStoreFloat4x4(&c.WorldViewProj, XMMatrixTranspose(worldViewProj));

  c.EyePosW = XMFLOAT3(x, y, z);

  XMVECTOR lightDir = XMVector3Normalize(
      XMVectorSet(-0.5f, -1.0f, 0.7f, 0.0f));  // параметры света
  XMStoreFloat3(&c.LightDir, lightDir);
  c.LightColor = XMFLOAT3(1.0f, 1.0f, 0.95f);
  c.AmbientColor = XMFLOAT3(0.15f, 0.15f, 0.2f);
  c.SpecularPower = 32.0f;
  c.SpecularStrength = 0.6f;

  mObjectCB->CopyData(0, c);  // запись в константный буфер
}

void BoxApp::Draw(const GameTimer& gt) {
  ThrowIfFailed(mDirectCmdListAlloc->Reset());
  ThrowIfFailed(mCommandList->Reset(mDirectCmdListAlloc.Get(), mPSO.Get()));

  mCommandList->RSSetViewports(1, &mScreenViewport);
  mCommandList->RSSetScissorRects(1, &mScissorRect);

  auto toRenderTarget =
      CD3DX12_RESOURCE_BARRIER::Transition(  // барьер PRESENT -> RENDER_TARGET
          CurrentBackBuffer(), D3D12_RESOURCE_STATE_PRESENT,
          D3D12_RESOURCE_STATE_RENDER_TARGET);
  mCommandList->ResourceBarrier(1, &toRenderTarget);

  mCommandList->ClearRenderTargetView(
      CurrentBackBufferView(),  // очистка цвета и глубины
      Colors::LightSteelBlue, 0, nullptr);
  mCommandList->ClearDepthStencilView(
      DepthStencilView(), D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL,
      1.0f, 0, 0, nullptr);

  D3D12_CPU_DESCRIPTOR_HANDLE rtv = CurrentBackBufferView();
  D3D12_CPU_DESCRIPTOR_HANDLE dsv = DepthStencilView();
  mCommandList->OMSetRenderTargets(1, &rtv, true, &dsv);

  ID3D12DescriptorHeap* descriptorHeaps[] = {mCbvHeap.Get()};
  mCommandList->SetDescriptorHeaps(_countof(descriptorHeaps),
                                   descriptorHeaps);  // куча дескрипторов

  mCommandList->SetGraphicsRootSignature(
      mRootSignature.Get());  // root signature

  mCommandList->IASetVertexBuffers(
      0, 1, &mVbv);  // Input Assembler: буферы и топология
  mCommandList->IASetIndexBuffer(&mIbv);
  mCommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  mCommandList->SetGraphicsRootDescriptorTable(  // привязка CBV к b0
      0, mCbvHeap->GetGPUDescriptorHandleForHeapStart());

  mCommandList->DrawIndexedInstanced(mIndexCount, 1, 0, 0, 0);

  auto toPresent =
      CD3DX12_RESOURCE_BARRIER::Transition(  // барьер RENDER_TARGET -> PRESENT
          CurrentBackBuffer(), D3D12_RESOURCE_STATE_RENDER_TARGET,
          D3D12_RESOURCE_STATE_PRESENT);
  mCommandList->ResourceBarrier(1, &toPresent);

  ThrowIfFailed(mCommandList->Close());

  ID3D12CommandList* cmdsLists[] = {mCommandList.Get()};
  mCommandQueue->ExecuteCommandLists(_countof(cmdsLists), cmdsLists);

  ThrowIfFailed(mSwapChain->Present(0, 0));
  mCurrBackBuffer = (mCurrBackBuffer + 1) % SwapChainBufferCount;

  FlushCommandQueue();
}

void BoxApp::OnMouseDown(WPARAM btnState, int x, int y) {
  mLastMousePos.x = x;
  mLastMousePos.y = y;
  SetCapture(mhMainWnd);
}

void BoxApp::OnMouseUp(WPARAM btnState, int x, int y) { ReleaseCapture(); }

void BoxApp::OnMouseMove(WPARAM btnState, int x,
                         int y) {  // камера мышью: ЛКМ вращение, ПКМ зум
  if ((btnState & MK_LBUTTON) != 0) {
    float dx =
        XMConvertToRadians(0.25f * static_cast<float>(x - mLastMousePos.x));
    float dy =
        XMConvertToRadians(0.25f * static_cast<float>(y - mLastMousePos.y));

    mTheta += dx;
    mPhi += dy;
    mPhi = MathHelper::Clamp(mPhi, 0.1f, MathHelper::Pi - 0.1f);
  } else if ((btnState & MK_RBUTTON) != 0) {
    float dx = 0.005f * static_cast<float>(x - mLastMousePos.x);
    float dy = 0.005f * static_cast<float>(y - mLastMousePos.y);

    mRadius += dx - dy;
    mRadius = MathHelper::Clamp(mRadius, 3.0f, 15.0f);
  }

  mLastMousePos.x = x;
  mLastMousePos.y = y;
}

void BoxApp::BuildDescriptorHeaps() {
  D3D12_DESCRIPTOR_HEAP_DESC cbvHeapDesc;
  cbvHeapDesc.NumDescriptors = 1;
  cbvHeapDesc.Type =
      D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;  // куча CBV_SRV_UAV,
                                               // shader-visible
  cbvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  cbvHeapDesc.NodeMask = 0;

  ThrowIfFailed(
      md3dDevice->CreateDescriptorHeap(&cbvHeapDesc, IID_PPV_ARGS(&mCbvHeap)));
}

void BoxApp::BuildConstantBuffers() {
  mObjectCB = std::make_unique<UploadBuffer<ObjectConstants>>(
      md3dDevice.Get(),  // константный буфер в UPLOAD
      1, true);

  D3D12_CONSTANT_BUFFER_VIEW_DESC cbvDesc;
  cbvDesc.BufferLocation = mObjectCB->Resource()->GetGPUVirtualAddress();
  cbvDesc.SizeInBytes =
      d3dUtil::CalcConstantBufferByteSize(sizeof(ObjectConstants));

  md3dDevice->CreateConstantBufferView(  // дескриптор CBV
      &cbvDesc, mCbvHeap->GetCPUDescriptorHandleForHeapStart());
}

void BoxApp::BuildRootSignature() {
  CD3DX12_DESCRIPTOR_RANGE cbvTable;
  cbvTable.Init(D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 0);

  CD3DX12_ROOT_PARAMETER slotRootParameter[1];
  slotRootParameter[0].InitAsDescriptorTable(
      1, &cbvTable);  // root signature: таблица с CBV в b0

  CD3DX12_ROOT_SIGNATURE_DESC rootSigDesc(
      1, slotRootParameter, 0, nullptr,
      D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);

  ComPtr<ID3DBlob> serializedRootSig = nullptr;
  ComPtr<ID3DBlob> errorBlob = nullptr;
  HRESULT hr = D3D12SerializeRootSignature(
      &rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1,
      serializedRootSig.GetAddressOf(), errorBlob.GetAddressOf());

  if (errorBlob != nullptr) {
    ::OutputDebugStringA((char*)errorBlob->GetBufferPointer());
  }
  ThrowIfFailed(hr);

  ThrowIfFailed(md3dDevice->CreateRootSignature(
      0, serializedRootSig->GetBufferPointer(),
      serializedRootSig->GetBufferSize(), IID_PPV_ARGS(&mRootSignature)));
}

void BoxApp::BuildShadersAndInputLayout() {
  std::wstring shaderPath = ExeDir() + L"Shaders\\color.hlsl";
  mvsByteCode = d3dUtil::CompileShader(shaderPath, nullptr, "VS",
                                       "vs_5_0");  // компиляция VS и PS
  mpsByteCode = d3dUtil::CompileShader(shaderPath, nullptr, "PS", "ps_5_0");

  mInputLayout = {
      // input layout: позиция + нормаль
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
  };
}

void BoxApp::BuildBoxGeometry() {
  const float s = 1.0f;
  std::array<Vertex, 24> vertices = {
      // 24 вершины: у каждой грани своя нормаль
      Vertex{XMFLOAT3(-s, -s, -s), XMFLOAT3(0, 0, -1)},
      Vertex{XMFLOAT3(-s, +s, -s), XMFLOAT3(0, 0, -1)},
      Vertex{XMFLOAT3(+s, +s, -s), XMFLOAT3(0, 0, -1)},
      Vertex{XMFLOAT3(+s, -s, -s), XMFLOAT3(0, 0, -1)},
      Vertex{XMFLOAT3(-s, -s, +s), XMFLOAT3(0, 0, 1)},
      Vertex{XMFLOAT3(+s, -s, +s), XMFLOAT3(0, 0, 1)},
      Vertex{XMFLOAT3(+s, +s, +s), XMFLOAT3(0, 0, 1)},
      Vertex{XMFLOAT3(-s, +s, +s), XMFLOAT3(0, 0, 1)},
      Vertex{XMFLOAT3(-s, +s, -s), XMFLOAT3(0, 1, 0)},
      Vertex{XMFLOAT3(-s, +s, +s), XMFLOAT3(0, 1, 0)},
      Vertex{XMFLOAT3(+s, +s, +s), XMFLOAT3(0, 1, 0)},
      Vertex{XMFLOAT3(+s, +s, -s), XMFLOAT3(0, 1, 0)},
      Vertex{XMFLOAT3(-s, -s, -s), XMFLOAT3(0, -1, 0)},
      Vertex{XMFLOAT3(+s, -s, -s), XMFLOAT3(0, -1, 0)},
      Vertex{XMFLOAT3(+s, -s, +s), XMFLOAT3(0, -1, 0)},
      Vertex{XMFLOAT3(-s, -s, +s), XMFLOAT3(0, -1, 0)},
      Vertex{XMFLOAT3(-s, -s, +s), XMFLOAT3(-1, 0, 0)},
      Vertex{XMFLOAT3(-s, +s, +s), XMFLOAT3(-1, 0, 0)},
      Vertex{XMFLOAT3(-s, +s, -s), XMFLOAT3(-1, 0, 0)},
      Vertex{XMFLOAT3(-s, -s, -s), XMFLOAT3(-1, 0, 0)},
      Vertex{XMFLOAT3(+s, -s, -s), XMFLOAT3(1, 0, 0)},
      Vertex{XMFLOAT3(+s, +s, -s), XMFLOAT3(1, 0, 0)},
      Vertex{XMFLOAT3(+s, +s, +s), XMFLOAT3(1, 0, 0)},
      Vertex{XMFLOAT3(+s, -s, +s), XMFLOAT3(1, 0, 0)},
  };

  std::array<std::uint16_t, 36> indices;  // 36 индексов, triangle list
  for (std::uint16_t f = 0; f < 6; ++f) {
    std::uint16_t b = f * 4;
    std::uint16_t* i = &indices[f * 6];
    i[0] = b + 0;
    i[1] = b + 1;
    i[2] = b + 2;
    i[3] = b + 0;
    i[4] = b + 2;
    i[5] = b + 3;
  }

  const UINT vbByteSize = (UINT)vertices.size() * sizeof(Vertex);
  const UINT ibByteSize = (UINT)indices.size() * sizeof(std::uint16_t);

  mVertexBuffer =
      d3dUtil::CreateDefaultBuffer(  // вершины и индексы в DEFAULT через UPLOAD
          md3dDevice.Get(), mCommandList.Get(), vertices.data(), vbByteSize,
          mVertexBufferUploader);
  mIndexBuffer = d3dUtil::CreateDefaultBuffer(
      md3dDevice.Get(), mCommandList.Get(), indices.data(), ibByteSize,
      mIndexBufferUploader);

  mVbv.BufferLocation = mVertexBuffer->GetGPUVirtualAddress();
  mVbv.StrideInBytes = sizeof(Vertex);
  mVbv.SizeInBytes = vbByteSize;

  mIbv.BufferLocation = mIndexBuffer->GetGPUVirtualAddress();
  mIbv.Format = DXGI_FORMAT_R16_UINT;
  mIbv.SizeInBytes = ibByteSize;

  mIndexCount = (UINT)indices.size();
}

void BoxApp::BuildPSO() {  // PSO: всё состояние конвейера
  D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc;
  ZeroMemory(&psoDesc, sizeof(D3D12_GRAPHICS_PIPELINE_STATE_DESC));

  psoDesc.InputLayout = {mInputLayout.data(), (UINT)mInputLayout.size()};
  psoDesc.pRootSignature = mRootSignature.Get();
  psoDesc.VS = {reinterpret_cast<BYTE*>(mvsByteCode->GetBufferPointer()),
                mvsByteCode->GetBufferSize()};
  psoDesc.PS = {reinterpret_cast<BYTE*>(mpsByteCode->GetBufferPointer()),
                mpsByteCode->GetBufferSize()};
  psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(
      D3D12_DEFAULT);  // растеризатор, блендинг, тест глубины
  psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
  psoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
  psoDesc.SampleMask = UINT_MAX;
  psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  psoDesc.NumRenderTargets = 1;
  psoDesc.RTVFormats[0] = mBackBufferFormat;
  psoDesc.SampleDesc.Count = 1;
  psoDesc.SampleDesc.Quality = 0;
  psoDesc.DSVFormat = mDepthStencilFormat;

  ThrowIfFailed(md3dDevice->CreateGraphicsPipelineState(
      &psoDesc, IID_PPV_ARGS(&mPSO)));  // создание PSO
}
