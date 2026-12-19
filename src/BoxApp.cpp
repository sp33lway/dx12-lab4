#include "Common/D3DApp.h"
#include "Common/UploadBuffer.h"
#include "Common/MathHelper.h"

using Microsoft::WRL::ComPtr;
using namespace DirectX;

struct Vertex {
	XMFLOAT3 Pos;
	XMFLOAT3 Normal;
	XMFLOAT4 Color;
};

// Must match cbPerObject in Shaders/color.hlsl (16-byte packing rules).
struct ObjectConstants {
	XMFLOAT4X4 World = MathHelper::Identity4x4();
	XMFLOAT4X4 WorldInvTranspose = MathHelper::Identity4x4();
	XMFLOAT4X4 WorldViewProj = MathHelper::Identity4x4();

	XMFLOAT3 EyePosW = { 0.0f, 0.0f, 0.0f };
	float SpecularPower = 32.0f;

	XMFLOAT3 LightDir = { 0.0f, -1.0f, 0.0f };
	float SpecularStrength = 0.6f;

	XMFLOAT3 LightColor = { 1.0f, 1.0f, 1.0f };
	float Pad0 = 0.0f;

	XMFLOAT3 AmbientColor = { 0.15f, 0.15f, 0.15f };
	float Pad1 = 0.0f;
};

// Directory of the running .exe, so shaders are found no matter what the working directory is.
static std::wstring ExeDir()
{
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
	std::unique_ptr<MeshGeometry> mBoxGeo = nullptr;

	ComPtr<ID3DBlob> mvsByteCode = nullptr;
	ComPtr<ID3DBlob> mpsByteCode = nullptr;

	std::vector<D3D12_INPUT_ELEMENT_DESC> mInputLayout;

	ComPtr<ID3D12PipelineState> mPSO = nullptr;

	XMFLOAT4X4 mProj = MathHelper::Identity4x4();

	// Orbit camera (spherical coordinates around the origin)
	float mTheta = 1.5f * XM_PI;
	float mPhi = 0.35f * XM_PI;
	float mRadius = 5.0f;

	POINT mLastMousePos = { 0, 0 };
};

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE prevInstance, PSTR cmdLine, int showCmd)
{
	// Enable run-time memory check for debug builds
#if defined(DEBUG) | defined(_DEBUG)
	_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif
	try {
		BoxApp theApp(hInstance);
		if (!theApp.Initialize()) {
			return 0;
		}
		return theApp.Run();
	}
	catch (DxException& e) {
		MessageBox(nullptr, e.ToString().c_str(), L"HR Failed", MB_OK);
		return 0;
	}
}

BoxApp::BoxApp(HINSTANCE hInstance) : D3DApp(hInstance)
{
	mMainWndCaption = L"DX12 Lab 4 - Phong";
}

bool BoxApp::Initialize() {
	if (!D3DApp::Initialize()) {
		return false;
	}

	// Reset the command list to prep for initialization commands
	ThrowIfFailed(mCommandList->Reset(mDirectCmdListAlloc.Get(), nullptr));

	BuildDescriptorHeaps();
	BuildConstantBuffers();
	BuildRootSignature();
	BuildShadersAndInputLayout();
	BuildBoxGeometry();
	BuildPSO();

	// Execute the initialization commands
	ThrowIfFailed(mCommandList->Close());
	ID3D12CommandList* cmdsLists[] = { mCommandList.Get() };
	mCommandQueue->ExecuteCommandLists(_countof(cmdsLists), cmdsLists);

	// Wait until initialization is complete
	FlushCommandQueue();

	// Geometry is on the GPU now, the upload buffers are no longer needed
	mBoxGeo->DisposeUploaders();

	return true;
}

void BoxApp::OnResize() {
	D3DApp::OnResize();

	// The window resized, so update the aspect ratio and Projection matrix
	XMMATRIX P = XMMatrixPerspectiveFovLH(0.25f * XM_PI, AspectRatio(), 1.0f, 1000.0f);
	XMStoreFloat4x4(&mProj, P);
}

void BoxApp::Update(const GameTimer& gt) {
	// Camera position: spherical -> Cartesian (y is up)
	float x = mRadius * sinf(mPhi) * cosf(mTheta);
	float z = mRadius * sinf(mPhi) * sinf(mTheta);
	float y = mRadius * cosf(mPhi);

	XMVECTOR pos = XMVectorSet(x, y, z, 1.0f);
	XMVECTOR target = XMVectorZero();
	XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
	XMMATRIX view = XMMatrixLookAtLH(pos, target, up);

	// Slowly spin the cube so the lighting changes over time
	float t = gt.TotalTime();
	XMMATRIX world = XMMatrixRotationY(0.6f * t) * XMMatrixRotationX(0.3f * t);
	XMMATRIX proj = XMLoadFloat4x4(&mProj);
	XMMATRIX worldViewProj = world * view * proj;

	// HLSL expects column-major matrices by default, so transpose before upload
	ObjectConstants c;
	XMStoreFloat4x4(&c.World, XMMatrixTranspose(world));
	XMStoreFloat4x4(&c.WorldInvTranspose, XMMatrixTranspose(MathHelper::InverseTranspose(world)));
	XMStoreFloat4x4(&c.WorldViewProj, XMMatrixTranspose(worldViewProj));

	c.EyePosW = XMFLOAT3(x, y, z);

	XMVECTOR lightDir = XMVector3Normalize(XMVectorSet(-0.5f, -1.0f, 0.7f, 0.0f));
	XMStoreFloat3(&c.LightDir, lightDir);
	c.LightColor = XMFLOAT3(1.0f, 1.0f, 0.95f);
	c.AmbientColor = XMFLOAT3(0.15f, 0.15f, 0.2f);
	c.SpecularPower = 32.0f;
	c.SpecularStrength = 0.6f;

	mObjectCB->CopyData(0, c);
}

void BoxApp::Draw(const GameTimer& gt) {
	// Reuse the memory associated with command recording
	ThrowIfFailed(mDirectCmdListAlloc->Reset());
	ThrowIfFailed(mCommandList->Reset(mDirectCmdListAlloc.Get(), mPSO.Get()));

	mCommandList->RSSetViewports(1, &mScreenViewport);
	mCommandList->RSSetScissorRects(1, &mScissorRect);

	auto toRenderTarget = CD3DX12_RESOURCE_BARRIER::Transition(CurrentBackBuffer(),
		D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
	mCommandList->ResourceBarrier(1, &toRenderTarget);

	// Clear the back buffer and the depth buffer
	mCommandList->ClearRenderTargetView(CurrentBackBufferView(), Colors::LightSteelBlue, 0, nullptr);
	mCommandList->ClearDepthStencilView(DepthStencilView(),
		D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);

	// Specify the buffers we are going to render to
	D3D12_CPU_DESCRIPTOR_HANDLE rtv = CurrentBackBufferView();
	D3D12_CPU_DESCRIPTOR_HANDLE dsv = DepthStencilView();
	mCommandList->OMSetRenderTargets(1, &rtv, true, &dsv);

	ID3D12DescriptorHeap* descriptorHeaps[] = { mCbvHeap.Get() };
	mCommandList->SetDescriptorHeaps(_countof(descriptorHeaps), descriptorHeaps);

	mCommandList->SetGraphicsRootSignature(mRootSignature.Get());

	auto vbv = mBoxGeo->VertexBufferView();
	auto ibv = mBoxGeo->IndexBufferView();
	mCommandList->IASetVertexBuffers(0, 1, &vbv);
	mCommandList->IASetIndexBuffer(&ibv);
	mCommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	mCommandList->SetGraphicsRootDescriptorTable(0, mCbvHeap->GetGPUDescriptorHandleForHeapStart());

	mCommandList->DrawIndexedInstanced(mBoxGeo->DrawArgs["box"].IndexCount, 1, 0, 0, 0);

	auto toPresent = CD3DX12_RESOURCE_BARRIER::Transition(CurrentBackBuffer(),
		D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
	mCommandList->ResourceBarrier(1, &toPresent);

	ThrowIfFailed(mCommandList->Close());

	ID3D12CommandList* cmdsLists[] = { mCommandList.Get() };
	mCommandQueue->ExecuteCommandLists(_countof(cmdsLists), cmdsLists);

	// Swap the back and front buffers
	ThrowIfFailed(mSwapChain->Present(0, 0));
	mCurrBackBuffer = (mCurrBackBuffer + 1) % SwapChainBufferCount;

	// Wait until frame commands are complete (simple, not the fastest way)
	FlushCommandQueue();
}

void BoxApp::OnMouseDown(WPARAM btnState, int x, int y) {
	mLastMousePos.x = x;
	mLastMousePos.y = y;
	SetCapture(mhMainWnd);
}

void BoxApp::OnMouseUp(WPARAM btnState, int x, int y) {
	ReleaseCapture();
}

void BoxApp::OnMouseMove(WPARAM btnState, int x, int y) {
	if ((btnState & MK_LBUTTON) != 0) {
		// Orbit
		float dx = XMConvertToRadians(0.25f * static_cast<float>(x - mLastMousePos.x));
		float dy = XMConvertToRadians(0.25f * static_cast<float>(y - mLastMousePos.y));

		mTheta += dx;
		mPhi += dy;
		mPhi = MathHelper::Clamp(mPhi, 0.1f, MathHelper::Pi - 0.1f);
	}
	else if ((btnState & MK_RBUTTON) != 0) {
		// Zoom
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
	cbvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	cbvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	cbvHeapDesc.NodeMask = 0;

	ThrowIfFailed(md3dDevice->CreateDescriptorHeap(&cbvHeapDesc, IID_PPV_ARGS(&mCbvHeap)));
}

void BoxApp::BuildConstantBuffers() {
	mObjectCB = std::make_unique<UploadBuffer<ObjectConstants>>(md3dDevice.Get(), 1, true);

	D3D12_CONSTANT_BUFFER_VIEW_DESC cbvDesc;
	cbvDesc.BufferLocation = mObjectCB->Resource()->GetGPUVirtualAddress();
	cbvDesc.SizeInBytes = d3dUtil::CalcConstantBufferByteSize(sizeof(ObjectConstants));

	md3dDevice->CreateConstantBufferView(&cbvDesc, mCbvHeap->GetCPUDescriptorHandleForHeapStart());
}

void BoxApp::BuildRootSignature() {
	// One descriptor table with a single CBV (b0), visible to both VS and PS
	CD3DX12_DESCRIPTOR_RANGE cbvTable;
	cbvTable.Init(D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 0);

	CD3DX12_ROOT_PARAMETER slotRootParameter[1];
	slotRootParameter[0].InitAsDescriptorTable(1, &cbvTable);

	CD3DX12_ROOT_SIGNATURE_DESC rootSigDesc(1, slotRootParameter, 0, nullptr,
		D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);

	ComPtr<ID3DBlob> serializedRootSig = nullptr;
	ComPtr<ID3DBlob> errorBlob = nullptr;
	HRESULT hr = D3D12SerializeRootSignature(&rootSigDesc, D3D_ROOT_SIGNATURE_VERSION_1,
		serializedRootSig.GetAddressOf(), errorBlob.GetAddressOf());

	if (errorBlob != nullptr) {
		::OutputDebugStringA((char*)errorBlob->GetBufferPointer());
	}
	ThrowIfFailed(hr);

	ThrowIfFailed(md3dDevice->CreateRootSignature(0, serializedRootSig->GetBufferPointer(),
		serializedRootSig->GetBufferSize(), IID_PPV_ARGS(&mRootSignature)));
}

void BoxApp::BuildShadersAndInputLayout() {
	std::wstring shaderPath = ExeDir() + L"Shaders\\color.hlsl";
	mvsByteCode = d3dUtil::CompileShader(shaderPath, nullptr, "VS", "vs_5_0");
	mpsByteCode = d3dUtil::CompileShader(shaderPath, nullptr, "PS", "ps_5_0");

	mInputLayout = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 0,  D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};
}

void BoxApp::BuildBoxGeometry() {
	// 24 vertices: each face has its own 4 vertices so it gets its own flat normal.
	// Winding is clockwise when looking at the face from outside (DX default front face).
	const float s = 1.0f;
	const XMFLOAT4 cFront  = XMFLOAT4(0.90f, 0.30f, 0.30f, 1.0f);
	const XMFLOAT4 cBack   = XMFLOAT4(0.30f, 0.80f, 0.40f, 1.0f);
	const XMFLOAT4 cTop    = XMFLOAT4(0.30f, 0.50f, 0.90f, 1.0f);
	const XMFLOAT4 cBottom = XMFLOAT4(0.90f, 0.80f, 0.30f, 1.0f);
	const XMFLOAT4 cLeft   = XMFLOAT4(0.80f, 0.40f, 0.85f, 1.0f);
	const XMFLOAT4 cRight  = XMFLOAT4(0.30f, 0.85f, 0.85f, 1.0f);

	std::array<Vertex, 24> vertices =
	{
		// front (-Z)
		Vertex{ XMFLOAT3(-s, -s, -s), XMFLOAT3(0, 0, -1), cFront },
		Vertex{ XMFLOAT3(-s, +s, -s), XMFLOAT3(0, 0, -1), cFront },
		Vertex{ XMFLOAT3(+s, +s, -s), XMFLOAT3(0, 0, -1), cFront },
		Vertex{ XMFLOAT3(+s, -s, -s), XMFLOAT3(0, 0, -1), cFront },
		// back (+Z)
		Vertex{ XMFLOAT3(-s, -s, +s), XMFLOAT3(0, 0, 1), cBack },
		Vertex{ XMFLOAT3(+s, -s, +s), XMFLOAT3(0, 0, 1), cBack },
		Vertex{ XMFLOAT3(+s, +s, +s), XMFLOAT3(0, 0, 1), cBack },
		Vertex{ XMFLOAT3(-s, +s, +s), XMFLOAT3(0, 0, 1), cBack },
		// top (+Y)
		Vertex{ XMFLOAT3(-s, +s, -s), XMFLOAT3(0, 1, 0), cTop },
		Vertex{ XMFLOAT3(-s, +s, +s), XMFLOAT3(0, 1, 0), cTop },
		Vertex{ XMFLOAT3(+s, +s, +s), XMFLOAT3(0, 1, 0), cTop },
		Vertex{ XMFLOAT3(+s, +s, -s), XMFLOAT3(0, 1, 0), cTop },
		// bottom (-Y)
		Vertex{ XMFLOAT3(-s, -s, -s), XMFLOAT3(0, -1, 0), cBottom },
		Vertex{ XMFLOAT3(+s, -s, -s), XMFLOAT3(0, -1, 0), cBottom },
		Vertex{ XMFLOAT3(+s, -s, +s), XMFLOAT3(0, -1, 0), cBottom },
		Vertex{ XMFLOAT3(-s, -s, +s), XMFLOAT3(0, -1, 0), cBottom },
		// left (-X)
		Vertex{ XMFLOAT3(-s, -s, +s), XMFLOAT3(-1, 0, 0), cLeft },
		Vertex{ XMFLOAT3(-s, +s, +s), XMFLOAT3(-1, 0, 0), cLeft },
		Vertex{ XMFLOAT3(-s, +s, -s), XMFLOAT3(-1, 0, 0), cLeft },
		Vertex{ XMFLOAT3(-s, -s, -s), XMFLOAT3(-1, 0, 0), cLeft },
		// right (+X)
		Vertex{ XMFLOAT3(+s, -s, -s), XMFLOAT3(1, 0, 0), cRight },
		Vertex{ XMFLOAT3(+s, +s, -s), XMFLOAT3(1, 0, 0), cRight },
		Vertex{ XMFLOAT3(+s, +s, +s), XMFLOAT3(1, 0, 0), cRight },
		Vertex{ XMFLOAT3(+s, -s, +s), XMFLOAT3(1, 0, 0), cRight },
	};

	// Two triangles per face: (0,1,2) and (0,2,3) relative to the face's first vertex
	std::array<std::uint16_t, 36> indices;
	for (std::uint16_t f = 0; f < 6; ++f) {
		std::uint16_t b = f * 4;
		std::uint16_t* i = &indices[f * 6];
		i[0] = b + 0; i[1] = b + 1; i[2] = b + 2;
		i[3] = b + 0; i[4] = b + 2; i[5] = b + 3;
	}

	const UINT vbByteSize = (UINT)vertices.size() * sizeof(Vertex);
	const UINT ibByteSize = (UINT)indices.size() * sizeof(std::uint16_t);

	mBoxGeo = std::make_unique<MeshGeometry>();
	mBoxGeo->Name = "boxGeo";

	ThrowIfFailed(D3DCreateBlob(vbByteSize, &mBoxGeo->VertexBufferCPU));
	CopyMemory(mBoxGeo->VertexBufferCPU->GetBufferPointer(), vertices.data(), vbByteSize);

	ThrowIfFailed(D3DCreateBlob(ibByteSize, &mBoxGeo->IndexBufferCPU));
	CopyMemory(mBoxGeo->IndexBufferCPU->GetBufferPointer(), indices.data(), ibByteSize);

	mBoxGeo->VertexBufferGPU = d3dUtil::CreateDefaultBuffer(md3dDevice.Get(), mCommandList.Get(),
		vertices.data(), vbByteSize, mBoxGeo->VertexBufferUploader);

	mBoxGeo->IndexBufferGPU = d3dUtil::CreateDefaultBuffer(md3dDevice.Get(), mCommandList.Get(),
		indices.data(), ibByteSize, mBoxGeo->IndexBufferUploader);

	mBoxGeo->VertexByteStride = sizeof(Vertex);
	mBoxGeo->VertexBufferByteSize = vbByteSize;
	mBoxGeo->IndexFormat = DXGI_FORMAT_R16_UINT;
	mBoxGeo->IndexBufferByteSize = ibByteSize;

	SubmeshGeometry submesh;
	submesh.IndexCount = (UINT)indices.size();
	submesh.StartIndexLocation = 0;
	submesh.BaseVertexLocation = 0;

	mBoxGeo->DrawArgs["box"] = submesh;
}

void BoxApp::BuildPSO() {
	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc;
	ZeroMemory(&psoDesc, sizeof(D3D12_GRAPHICS_PIPELINE_STATE_DESC));

	psoDesc.InputLayout = { mInputLayout.data(), (UINT)mInputLayout.size() };
	psoDesc.pRootSignature = mRootSignature.Get();
	psoDesc.VS = {
		reinterpret_cast<BYTE*>(mvsByteCode->GetBufferPointer()),
		mvsByteCode->GetBufferSize()
	};
	psoDesc.PS = {
		reinterpret_cast<BYTE*>(mpsByteCode->GetBufferPointer()),
		mpsByteCode->GetBufferSize()
	};
	psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
	psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
	psoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
	psoDesc.SampleMask = UINT_MAX;
	psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	psoDesc.NumRenderTargets = 1;
	psoDesc.RTVFormats[0] = mBackBufferFormat;
	psoDesc.SampleDesc.Count = 1;
	psoDesc.SampleDesc.Quality = 0;
	psoDesc.DSVFormat = mDepthStencilFormat;

	ThrowIfFailed(md3dDevice->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&mPSO)));
}
