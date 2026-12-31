// Exercise the generated D3D12 conversion shaders across the input-prefix fence on WARP.
// This validates DXIL pipeline creation, input packing, prefix readiness, result waiting and output unpacking.
// The HIP import itself requires a compatible AMD device and is validated by the runtime smoke test.
// Usage: test_d3d12_native_vram.exe [--warp]
#include "d4r_d3d12_split.h"
#include "d4r_split_shaders.h"
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
static constexpr UINT kWidth = 8;
static constexpr UINT kHeight = 8;
static constexpr UINT kRowPitch = 256;
static constexpr UINT64 kCanonicalBytes = kWidth * kHeight * 8;
static constexpr UINT64 kCanonicalReadbackOffset = 1024;
static constexpr UINT64 kOutputReadbackOffset = 4096;

static void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}

static ComPtr<ID3D12Resource> create_buffer(ID3D12Device* device, UINT64 bytes, D3D12_HEAP_TYPE heapType,
                                            D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = heapType;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    ComPtr<ID3D12Resource> resource;
    check(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                                    IID_PPV_ARGS(&resource))),
          "CreateCommittedResource(buffer)");
    return resource;
}

static ComPtr<ID3D12Resource> create_texture(ID3D12Device* device, D3D12_RESOURCE_STATES state,
                                             D3D12_RESOURCE_FLAGS flags)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = kWidth;
    desc.Height = kHeight;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc.Flags = flags;
    ComPtr<ID3D12Resource> resource;
    check(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                                    IID_PPV_ARGS(&resource))),
          "CreateCommittedResource(texture)");
    return resource;
}

static void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
                       D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    list->ResourceBarrier(1, &barrier);
}

static bool wait(ID3D12Fence* fence, UINT64 value, HANDLE event, DWORD timeout)
{
    return SUCCEEDED(fence->SetEventOnCompletion(value, event)) &&
           WaitForSingleObject(event, timeout) == WAIT_OBJECT_0;
}

struct Completion
{
    bool executed = false;
    bool discarded = false;
};

static void complete(void* owner, bool executed)
{
    auto* completion = static_cast<Completion*>(owner);
    completion->executed = executed;
    completion->discarded = !executed;
}

static int run(ID3D12Device* device)
{
    try
    {
        ComPtr<ID3D12CommandQueue> queue;
        D3D12_COMMAND_QUEUE_DESC queueDesc{};
        queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        check(SUCCEEDED(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue))), "CreateCommandQueue");

        ComPtr<ID3D12CommandAllocator> allocator[2];
        ComPtr<ID3D12GraphicsCommandList> list[2];
        for (int i = 0; i < 2; ++i)
        {
            check(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator[i]))),
                  "CreateCommandAllocator");
            check(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator[i].Get(), nullptr,
                                                       IID_PPV_ARGS(&list[i]))),
                  "CreateCommandList");
        }

        auto upload = create_buffer(device, 4096, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ,
                                    D3D12_RESOURCE_FLAG_NONE);
        auto readback = create_buffer(device, 8192, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST,
                                      D3D12_RESOURCE_FLAG_NONE);
        auto canonical = create_buffer(device, kCanonicalBytes, D3D12_HEAP_TYPE_DEFAULT,
                                       D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                       D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        auto input = create_texture(device, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
        auto output = create_texture(device, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                     D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

        uint8_t* mapped = nullptr;
        check(SUCCEEDED(upload->Map(0, nullptr, reinterpret_cast<void**>(&mapped))), "Map(upload)");
        auto* words = reinterpret_cast<uint32_t*>(mapped);
        for (UINT i = 0; i < 256; ++i)
            words[i] = 0x1000 + i;
        for (UINT y = 0; y < kHeight; ++y)
        {
            auto* pixels = reinterpret_cast<float*>(mapped + 1024 + y * kRowPitch);
            for (UINT x = 0; x < kWidth; ++x)
            {
                pixels[x * 4 + 0] = 0.25f;
                pixels[x * 4 + 1] = 0.5f;
                pixels[x * 4 + 2] = 0.75f;
                pixels[x * 4 + 3] = 1.0f;
            }
        }
        upload->Unmap(0, nullptr);

        ComPtr<ID3D12DescriptorHeap> descriptors;
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heapDesc.NumDescriptors = 2;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(SUCCEEDED(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&descriptors))), "CreateDescriptorHeap");
        const UINT increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_CPU_DESCRIPTOR_HANDLE cpu = descriptors->GetCPUDescriptorHandleForHeapStart();
        D3D12_GPU_DESCRIPTOR_HANDLE gpu = descriptors->GetGPUDescriptorHandleForHeapStart();
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(input.Get(), &srv, cpu);
        cpu.ptr += increment;
        gpu.ptr += increment;
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(output.Get(), nullptr, &uav, cpu);
        const D3D12_GPU_DESCRIPTOR_HANDLE outputGpu = gpu;

        ComPtr<ID3D12RootSignature> inputRoot, outputRoot;
        ComPtr<ID3D12PipelineState> inputPipeline, outputPipeline;
        check(SUCCEEDED(device->CreateRootSignature(0, g_d4r_to_canonical, sizeof(g_d4r_to_canonical),
                                                     IID_PPV_ARGS(&inputRoot))),
              "CreateRootSignature(input)");
        D3D12_COMPUTE_PIPELINE_STATE_DESC inputDesc{};
        inputDesc.pRootSignature = inputRoot.Get();
        inputDesc.CS = {g_d4r_to_canonical, sizeof(g_d4r_to_canonical)};
        check(SUCCEEDED(device->CreateComputePipelineState(&inputDesc, IID_PPV_ARGS(&inputPipeline))),
              "CreateComputePipelineState(input)");
        check(SUCCEEDED(device->CreateRootSignature(0, g_d4r_from_canonical, sizeof(g_d4r_from_canonical),
                                                     IID_PPV_ARGS(&outputRoot))),
              "CreateRootSignature(output)");
        D3D12_COMPUTE_PIPELINE_STATE_DESC outputDesc{};
        outputDesc.pRootSignature = outputRoot.Get();
        outputDesc.CS = {g_d4r_from_canonical, sizeof(g_d4r_from_canonical)};
        check(SUCCEEDED(device->CreateComputePipelineState(&outputDesc, IID_PPV_ARGS(&outputPipeline))),
              "CreateComputePipelineState(output)");

        ComPtr<ID3D12Fence> resultFence, prefixFence, retireFence;
        check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&resultFence))), "result fence");
        check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&prefixFence))), "prefix fence");
        check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&retireFence))), "retire fence");
        HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        check(event != nullptr, "CreateEvent");

        for (int i = 0; i < 2; ++i)
            check(SUCCEEDED(list[i]->Close()) && SUCCEEDED(list[i]->Reset(allocator[i].Get(), nullptr)),
                  "initialize command list");
        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = upload.Get();
        source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        source.PlacedFootprint.Offset = 1024;
        source.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        source.PlacedFootprint.Footprint.Width = kWidth;
        source.PlacedFootprint.Footprint.Height = kHeight;
        source.PlacedFootprint.Footprint.Depth = 1;
        source.PlacedFootprint.Footprint.RowPitch = kRowPitch;
        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = input.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list[0]->CopyBufferRegion(readback.Get(), 0, upload.Get(), 0, 256);
        list[0]->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
        transition(list[0].Get(), input.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        ID3D12DescriptorHeap* descriptorHeaps[] = {descriptors.Get()};
        list[0]->SetDescriptorHeaps(1, descriptorHeaps);
        list[0]->SetComputeRootSignature(inputRoot.Get());
        list[0]->SetPipelineState(inputPipeline.Get());
        const uint32_t constants[4] = {kWidth, kHeight, kWidth * 8, 0};
        list[0]->SetComputeRoot32BitConstants(0, 4, constants, 0);
        list[0]->SetComputeRootDescriptorTable(1, descriptors->GetGPUDescriptorHandleForHeapStart());
        list[0]->SetComputeRootUnorderedAccessView(2, canonical->GetGPUVirtualAddress());
        list[0]->Dispatch(1, 1, 1);
        D3D12_RESOURCE_BARRIER canonicalBarrier{};
        canonicalBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        canonicalBarrier.UAV.pResource = canonical.Get();
        list[0]->ResourceBarrier(1, &canonicalBarrier);
        transition(list[0].Get(), canonical.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_COPY_SOURCE);
        list[0]->CopyBufferRegion(readback.Get(), kCanonicalReadbackOffset, canonical.Get(), 0, kCanonicalBytes);
        transition(list[0].Get(), canonical.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

        Completion completion;
        check(d4r_split::begin(list[0].Get(), list[1].Get(), resultFence.Get(), 1, retireFence.Get(), 1,
                               complete, &completion, nullptr, nullptr, prefixFence.Get(), 1),
              "begin command-list split");
        list[0]->SetDescriptorHeaps(1, descriptorHeaps);
        list[0]->SetComputeRootSignature(outputRoot.Get());
        list[0]->SetPipelineState(outputPipeline.Get());
        list[0]->SetComputeRoot32BitConstants(0, 4, constants, 0);
        list[0]->SetComputeRootShaderResourceView(1, canonical->GetGPUVirtualAddress());
        list[0]->SetComputeRootDescriptorTable(2, outputGpu);
        list[0]->Dispatch(1, 1, 1);
        D3D12_RESOURCE_BARRIER outputBarrier{};
        outputBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        outputBarrier.UAV.pResource = output.Get();
        list[0]->ResourceBarrier(1, &outputBarrier);
        transition(list[0].Get(), output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION outputSource{};
        outputSource.pResource = output.Get();
        outputSource.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION outputDestination{};
        outputDestination.pResource = readback.Get();
        outputDestination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        outputDestination.PlacedFootprint.Offset = kOutputReadbackOffset;
        outputDestination.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        outputDestination.PlacedFootprint.Footprint.Width = kWidth;
        outputDestination.PlacedFootprint.Footprint.Height = kHeight;
        outputDestination.PlacedFootprint.Footprint.Depth = 1;
        outputDestination.PlacedFootprint.Footprint.RowPitch = kRowPitch;
        list[0]->CopyTextureRegion(&outputDestination, 0, 0, 0, &outputSource, nullptr);
        check(SUCCEEDED(list[0]->Close()), "Close(split list)");
        ID3D12CommandList* batch[] = {list[0].Get()};
        queue->ExecuteCommandLists(1, batch);
        check(completion.executed && !completion.discarded, "split completion callback");
        check(wait(prefixFence.Get(), 1, event, 10000), "input-prefix fence did not signal");
        check(retireFence->GetCompletedValue() < 1, "output ran before the result fence");

        uint32_t* read = nullptr;
        check(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(&read))), "Map(prefix readback)");
        const bool prefixReady = read[256] == 0x38003400u && read[257] == 0x3c003a00u;
        readback->Unmap(0, nullptr);
        check(prefixReady, "prefix fence signalled before the input shader output was ready");

        check(SUCCEEDED(resultFence->Signal(1)), "signal result fence");
        check(wait(retireFence.Get(), 1, event, 10000), "output part did not retire");
        check(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(&read))), "Map(output readback)");
        const auto* outputPixels = reinterpret_cast<const float*>(
            reinterpret_cast<const uint8_t*>(read) + kOutputReadbackOffset);
        bool outputMatches = true;
        for (UINT y = 0; y < kHeight; ++y)
            for (UINT x = 0; x < kWidth; ++x)
            {
                const float* pixel = reinterpret_cast<const float*>(
                    reinterpret_cast<const uint8_t*>(outputPixels) + y * kRowPitch + x * 4 * sizeof(float));
                outputMatches &= pixel[0] == 0.25f && pixel[1] == 0.5f && pixel[2] == 0.75f && pixel[3] == 1.0f;
            }
        readback->Unmap(0, nullptr);
        CloseHandle(event);
        check(outputMatches, "output shader did not restore the input pixels");
        std::puts("native D3D12 VRAM shaders and input-prefix fence: all checks passed");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "native D3D12 VRAM/fence regression failed: %s\n", error.what());
        return 1;
    }
}

int main(int argc, char** argv)
{
    ComPtr<IDXGIAdapter> adapter;
    if (argc > 1 && std::strcmp(argv[1], "--warp") == 0)
    {
        ComPtr<IDXGIFactory4> factory;
        if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))) ||
            FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))))
            return std::fputs("no WARP adapter\n", stderr), 1;
    }
    ComPtr<ID3D12Device> device;
    const HRESULT hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device));
    if (FAILED(hr))
        return std::fprintf(stderr, "D3D12CreateDevice failed: 0x%08lx\n", static_cast<unsigned long>(hr)), 1;
    const char* failure = "";
    if (!d4r_split::install(device.Get(), &failure))
        return std::fprintf(stderr, "D3D12 split hooks failed: %s\n", failure), 1;
    return run(device.Get());
}
