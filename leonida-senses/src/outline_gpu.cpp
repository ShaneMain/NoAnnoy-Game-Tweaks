#include "outline_gpu.h"

#include <vulkan/vulkan_core.h>

#include <cmath>
#include <cstring>

namespace outline {
namespace {

constexpr uint32_t kCode[] = {
#include "outline.spv.inc"
};

struct Push {
    float local[3][4], lo[4], hi[4], colour[4];
    int32_t corner[2];
    uint32_t flags;
    float phase;
    float grow[4];
};
static_assert(sizeof(Push) == 128, "what the shader reads, within the 128 bytes every device has");

#define FUNCTIONS(X)                                                                                                     \
    X(CreateShaderModule) X(DestroyShaderModule) X(CreateDescriptorSetLayout) X(CreatePipelineLayout)                    \
    X(CreateComputePipelines) X(CreateDescriptorPool) X(AllocateDescriptorSets) X(UpdateDescriptorSets)                  \
    X(CreateImageView) X(DestroyImageView) X(CmdPipelineBarrier) X(CmdBindPipeline) X(CmdBindDescriptorSets)             \
    X(CmdPushConstants) X(CmdDispatch) X(CreateBuffer) X(GetBufferMemoryRequirements) X(AllocateMemory)                 \
    X(BindBufferMemory) X(CmdUpdateBuffer)
struct Functions {
#define X(name) PFN_vk##name name;
    FUNCTIONS(X)
#undef X
} vk;

constexpr int kFrames = 16;  // far more than are ever in flight: a slot's views and set are free again by then
VkDevice g_device = VK_NULL_HANDLE;
VkPipelineLayout g_layout = VK_NULL_HANDLE;
VkPipeline g_pipeline = VK_NULL_HANDLE;
VkDescriptorSet g_sets[kFrames];
VkImageView g_views[kFrames][2];
VkBuffer g_bodies = VK_NULL_HANDLE;
int g_slot = 0;
const char* g_problem = nullptr;

bool fail(const char* why) {
    g_problem = why;
    return false;
}

template <class T> T handle(uint64_t v) { T t; static_assert(sizeof t == sizeof v, "64-bit"); std::memcpy(&t, &v, sizeof t); return t; }

bool prepare(const pengvin_pre_upscale_frame_t& f) {
    const auto device = handle<VkDevice>(f.device);
    if (g_pipeline && device == g_device) return true;
    if (g_problem) return false;
    if (g_device) return fail("the graphics device changed");
    g_device = device;
#define X(name)                                                                                         \
    vk.name = reinterpret_cast<PFN_vk##name>(f.get_device_proc_addr(f.device, "vk" #name));             \
    if (!vk.name) return fail("no vk" #name);
    FUNCTIONS(X)
#undef X
    VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, sizeof kCode, kCode};
    VkShaderModule code;
    if (vk.CreateShaderModule(device, &module, nullptr, &code)) return fail("the shader was refused");
    const VkDescriptorSetLayoutBinding bindings[3] = {{0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
                                                      {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
                                                      {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
    const VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 3, bindings};
    VkDescriptorSetLayout sets;
    if (vk.CreateDescriptorSetLayout(device, &set, nullptr, &sets)) return fail("no descriptor layout");
    const VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push)};
    const VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &sets, 1, &push};
    if (vk.CreatePipelineLayout(device, &layout, nullptr, &g_layout)) return fail("no pipeline layout");
    const VkDescriptorPoolSize sizes[3] = {{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kFrames}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kFrames}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, kFrames}};
    const VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, kFrames, 3, sizes};
    VkDescriptorPool from;
    if (vk.CreateDescriptorPool(device, &pool, nullptr, &from)) return fail("no descriptor pool");
    VkDescriptorSetLayout each[kFrames];
    for (auto& e : each) e = sets;
    const VkDescriptorSetAllocateInfo wanted{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, from, kFrames, each};
    if (vk.AllocateDescriptorSets(device, &wanted, g_sets)) return fail("no descriptor sets");
    // Written in the title's own command list, never from here, so any memory will do.
    const VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, kMostParts * 32, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
    if (vk.CreateBuffer(device, &buffer, nullptr, &g_bodies)) return fail("no buffer");
    VkMemoryRequirements needs;
    vk.GetBufferMemoryRequirements(device, g_bodies, &needs);
    VkDeviceMemory memory = VK_NULL_HANDLE;
    for (uint32_t type = 0; type < 32 && !memory; ++type) {
        const VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, needs.size, type};
        if (needs.memoryTypeBits >> type & 1 && vk.AllocateMemory(device, &a, nullptr, &memory)) memory = VK_NULL_HANDLE;
    }
    if (!memory || vk.BindBufferMemory(device, g_bodies, memory, 0)) return fail("no memory");
    const VkDescriptorBufferInfo whole{g_bodies, 0, VK_WHOLE_SIZE};
    for (const VkDescriptorSet set_ : g_sets) {
        VkWriteDescriptorSet w{};
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = set_, w.dstBinding = 2, w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, w.pBufferInfo = &whole;
        vk.UpdateDescriptorSets(device, 1, &w, 0, nullptr);
    }
    VkComputePipelineCreateInfo pipeline{};
    pipeline.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    pipeline.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, code, "main", nullptr};
    pipeline.layout = g_layout;
    const VkResult made = vk.CreateComputePipelines(device, VK_NULL_HANDLE, 1, &pipeline, nullptr, &g_pipeline);
    vk.DestroyShaderModule(device, code, nullptr);
    return made == VK_SUCCESS || fail("no pipeline");
}

bool bind(const pengvin_pre_upscale_frame_t& f, VkCommandBuffer cmd) {
    g_slot = (g_slot + 1) % kFrames;
    VkImageView* views = g_views[g_slot];
    for (int i = 0; i < 2; ++i) {
        if (views[i]) vk.DestroyImageView(g_device, views[i], nullptr);
        views[i] = VK_NULL_HANDLE;
    }
    VkImageViewCreateInfo v{};
    v.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    v.viewType = VK_IMAGE_VIEW_TYPE_2D;
    v.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    v.image = handle<VkImage>(f.color_image);
    v.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    VkImageViewUsageCreateInfo use{VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, nullptr, VK_IMAGE_USAGE_STORAGE_BIT};
    v.pNext = &use;
    if (vk.CreateImageView(g_device, &v, nullptr, &views[0])) return false;
    use.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
    v.image = handle<VkImage>(f.depth_image);
    v.format = VK_FORMAT_D32_SFLOAT_S8_UINT;
    v.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    if (vk.CreateImageView(g_device, &v, nullptr, &views[1])) return false;
    const VkDescriptorImageInfo images[2] = {{VK_NULL_HANDLE, views[0], VK_IMAGE_LAYOUT_GENERAL}, {VK_NULL_HANDLE, views[1], VK_IMAGE_LAYOUT_GENERAL}};
    VkWriteDescriptorSet w[2]{};
    for (uint32_t i = 0; i < 2; ++i) {
        w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[i].dstSet = g_sets[g_slot];
        w[i].dstBinding = i;
        w[i].descriptorCount = 1;
        w[i].descriptorType = i ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        w[i].pImageInfo = &images[i];
    }
    vk.UpdateDescriptorSets(g_device, 2, w, 0, nullptr);
    vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_pipeline);
    vk.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_layout, 0, 1, &g_sets[g_slot], 0, nullptr);
    return true;
}

float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// Pixel of a world point; false behind the camera.
bool project(const View& v, const float* p, float w, float h, float& x, float& y, float nearest) {
    const float r[3] = {p[0] - v.at[0], p[1] - v.at[1], p[2] - v.at[2]};
    const float d = -dot(r, v.axes[2]);
    if (d < nearest) return false;
    x = ((dot(r, v.axes[0]) * v.sx / d - v.jx) * .5f + .5f) * w;
    y = (.5f - (dot(r, v.axes[1]) * v.sy / d - v.jy) * .5f) * h;
    return true;
}

// The corners of a thing's box, and how far each is along the view.
void corners(const View& v, const Thing& t, float (&q)[8][3], float (&deep)[8]) {
    for (int c = 0; c < 8; ++c) {
        const auto corner = [&](int a) { return c >> a & 1 ? t.hi[a] + t.grow[a] : t.lo[a] - t.grow[a]; };
        for (int k = 0; k < 3; ++k) q[c][k] = t.at[k] + corner(0) * t.axes[0][k] + corner(1) * t.axes[1][k] + corner(2) * t.axes[2][k];
        const float rel[3] = {q[c][0] - v.at[0], q[c][1] - v.at[1], q[c][2] - v.at[2]};
        deep[c] = -dot(rel, v.axes[2]);
    }
}
bool before(const View& v, const Thing& t) {  // all of its box is before the camera
    float q[8][3], deep[8];
    corners(v, t, q, deep);
    for (const float d : deep)
        if (d < v.near * 2) return false;
    return true;
}

// The pixels a thing's box covers. A box that reaches behind the camera is cut off before the near plane: nothing nearer is in the picture.
void area(const View& v, const Thing& t, float w, float h, float& l, float& top, float& r, float& b) {
    float q[8][3], deep[8];
    corners(v, t, q, deep);
    const float cut = v.near * .5f;
    const auto reach = [&](const float* at) {
        float x, y;
        if (!project(v, at, w, h, x, y, cut * .9f)) return;
        l = std::fmin(l, x), r = std::fmax(r, x), top = std::fmin(top, y), b = std::fmax(b, y);
    };
    for (int c = 0; c < 8; ++c) {
        if (deep[c] >= cut) reach(q[c]);
        for (int a = 0; a < 3; ++a) {
            const int o = c | 1 << a;
            if (o == c || (deep[c] >= cut) == (deep[o] >= cut)) continue;
            const float part = (cut - deep[c]) / (deep[o] - deep[c]);
            float at[3];
            for (int k = 0; k < 3; ++k) at[k] = q[c][k] + (q[o][k] - q[c][k]) * part;
            reach(at);
        }
    }
}

void barrier(VkCommandBuffer cmd) {
    const VkMemoryBarrier all{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
    vk.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &all, 0, nullptr, 0, nullptr);
}

}  // namespace

const char* problem() { return g_problem ? g_problem : "none"; }

bool draw(const pengvin_pre_upscale_frame_t& f, const View& v, const Thing* things, int count, float width) {
    if (!f.device || !f.cmd || !f.color_image || !f.depth_image || !f.get_device_proc_addr || !f.color_width || !f.color_height) return false;
    if (!prepare(f)) return false;
    const auto cmd = handle<VkCommandBuffer>(f.cmd);
    const float w = float(f.color_width), h = float(f.color_height);
    const float line = std::fmin(std::fmax(width * h / 1440, .75f), 5.f);
    bool bound = false;
    // The bodies go to the GPU first: a sweep and an outline of the same one share it.
    static float ends[kMostParts * 2][4];
    static int first[256];
    int used = 0;
    for (int i = 0; i < count && i < 256; ++i) {
        const Thing& t = things[i];
        first[i] = -1;
        if (!(t.flags & kBody) || !t.body || t.parts < 1) continue;
        if (i && things[i - 1].body == t.body) { first[i] = first[i - 1]; continue; }
        if (used + t.parts * 2 > kMostParts * 2) continue;
        std::memcpy(ends[used], t.body, size_t(t.parts) * 32);
        first[i] = used, used += t.parts * 2;
    }
    if (used) {
        barrier(cmd);
        vk.CmdUpdateBuffer(cmd, g_bodies, 0, size_t(used) * 16, ends);
    }
    for (int i = 0; i < count; ++i) {
        const Thing& t = things[i];
        if (t.flags & kBody && (i >= 256 || first[i] < 0)) continue;
        float l = w, r = 0, top = h, b = 0;
        Push p{};
        p.flags = t.flags;
        p.phase = t.phase;
        std::memcpy(p.colour, t.colour, sizeof t.colour);
        p.colour[3] = t.strength;
        if (t.flags & kDot) {
            const float radius = h * .0032f;
            if (!project(v, t.at, w, h, p.lo[0], p.lo[1], v.near * 2)) continue;
            p.hi[3] = radius;
            l = p.lo[0] - radius * 2, r = p.lo[0] + radius * 2, top = p.lo[1] - radius * 2, b = p.lo[1] + radius * 2;
        } else {
            area(v, t, w, h, l, top, r, b);
            if (t.flags & kBody && !before(v, t)) l = top = 0, r = w, b = h;  // its parts may stick out of its box
            // (ndc * d, d, 1) to the camera's axes, to the world, to the thing's
            const float rel[3] = {v.at[0] - t.at[0], v.at[1] - t.at[1], v.at[2] - t.at[2]};
            for (int k = 0; k < 3; ++k) {
                const float cx = dot(t.axes[k], v.axes[0]) / v.sx, cy = dot(t.axes[k], v.axes[1]) / v.sy;
                p.local[k][0] = cx;
                p.local[k][1] = cy;
                p.local[k][2] = cx * v.jx + cy * v.jy - dot(t.axes[k], v.axes[2]);
                p.local[k][3] = dot(t.axes[k], rel);
            }
            std::memcpy(p.lo, t.lo, sizeof t.lo);
            std::memcpy(p.hi, t.hi, sizeof t.hi);
            p.lo[3] = v.near;
            p.hi[3] = line;
            std::memcpy(p.grow, t.grow, sizeof t.grow);
            if (t.flags & kBody) p.grow[0] = float(first[i]), p.grow[1] = float(t.parts);
            const float sum = t.flags & kBody ? 0 : std::fabs(t.up[0]) + std::fabs(t.up[1]) + std::fabs(t.up[2]);
            p.grow[3] = sum > 0 ? t.floor : -1e9f;
            if (sum > 0) {  // the direction in 24 bits: the sphere folded onto a square
                float o[2] = {t.up[0] / sum, t.up[1] / sum};
                if (t.up[2] < 0) {
                    const float x = o[0];
                    o[0] = std::copysign(1 - std::fabs(o[1]), x), o[1] = std::copysign(1 - std::fabs(x), o[1]);
                }
                p.flags |= uint32_t((o[0] * .5f + .5f) * 4095 + .5f) << 8 | uint32_t((o[1] * .5f + .5f) * 4095 + .5f) << 20;
            }
        }
        l = std::fmax(l - line - 2, 0), top = std::fmax(top - line - 2, 0), r = std::fmin(r + line + 2, w), b = std::fmin(b + line + 2, h);
        if (!(r > l) || !(b > top)) continue;
        if (!bound) {
            barrier(cmd);
            if (!bind(f, cmd)) return fail("the scene's images can't be used");
            bound = true;
        }
        p.corner[0] = int32_t(l), p.corner[1] = int32_t(top);
        vk.CmdPushConstants(cmd, g_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof p, &p);
        vk.CmdDispatch(cmd, (uint32_t(std::ceil(r)) - uint32_t(l) + 7) / 8, (uint32_t(std::ceil(b)) - uint32_t(top) + 7) / 8, 1);
        barrier(cmd);
    }
    return true;
}

}  // namespace outline
