#include "graphicsDebugTools.hpp"
#include "Graphics/buffer.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Modules/Helpers/utils.hpp"
#include "Modules/timer.hpp"
#include <cstdint>
#include <functional>
#include <imgui.h>
#include <mutex>
#include <string>

auto DebugTools::ReadbackDebugger::DrawGUI(const Graphics::GraphicsContext &context) -> Error {
  if (ImGui::Begin("Readback debugger")) {
    Utils::UnorderedErase(readbacks, [&context](ReadbackInfo &info) -> bool {
      std::unique_lock<std::mutex> lock(info.Readback->mutex);

      if (info.Readback->completed) {
        info.ReceivedAt = Timer::GetTime();
        info.ReceivedAtFrame = context.currentFrame;

        ImGui::Text("Readback \'%s\'", info.Name.data());
        ImGui::Text("Created at: %lu / %f , Received at: %lu / %f / #%lu", info.CreatedAtFrame, info.CreatedAt, info.ReceivedAtFrame, info.ReceivedAt, info.ID);

        ImGui::Indent();
        {
          const std::string &str = info.Decode(info.Readback->data->GetData(), info.Readback->data->GetSize());
          ImGui::Text("%s", str.data());
        }
        ImGui::Unindent();
      }

      return info.Readback->completed;
    });
  }
  ImGui::End();

  return {};
}
auto DebugTools::ReadbackDebugger::Readback(const Graphics::GraphicsContext &context, const std::string &name, const Ref<Graphics::Buffer> &buffer,
                                            const std::function<std::string(uint8_t const *data, uint64_t size)> &decode, uint64_t offset, uint64_t size)
    -> Error {
  auto readback = CHECK_RES(buffer->Readback(context, offset, size));
  static std::atomic<uint64_t> ReadbackIDs;

  ReadbackInfo info{
      .CreatedAt = Timer::GetTime(),
      .CreatedAtFrame = context.currentFrame,

      .Readback = readback,
      .Name = name,

      .ID = ReadbackIDs.fetch_add(1),

      .Decode = decode,
  };

  readbacks.emplace_back(info);

  return {};
}
