#pragma once

/**
 * @file beauty_pass.hpp
 * @brief 单个美颜渲染 Pass 的接口。
 *
 * 每个 Pass：configure(参数) → execute(输入帧, 输出帧, 人脸状态)。
 * 管线用 ping-pong 缓冲在多个 Pass 间交换 in/out。
 */

#include "api/frame.hpp"
#include "api/types.hpp"

namespace beatify {

struct FaceState;
struct BeautyParams;

/**
 * @brief 原子美颜步骤（磨皮、美白、Warp…）。
 *
 * 实现要求：可重复调用；不在 execute 内做阻塞式磁盘 IO。
 */
class IBeautyPass {
public:
	virtual ~IBeautyPass() = default;

	virtual PassId id() const = 0;

	/** @brief 根据用户参数更新内部系数（可每帧或仅在属性变更时调用）。 */
	virtual void configure(const BeautyParams &params) = 0;

	/**
	 * @brief 执行本 Pass。
	 * @param in    输入帧
	 * @param out   输出帧（可与 in 同对象，若实现支持原地）
	 * @param faces 当前帧人脸状态（可能来自缓存跟踪）
	 */
	virtual void execute(IFrame &in, IFrame &out, const FaceState &faces) = 0;
};

} // namespace beatify
