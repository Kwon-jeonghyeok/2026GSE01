#pragma once

namespace ash
{
    enum class BehaviorStatus
    {
        Failure,
        Success,
        Running
    };

    // Reactive composites: re-evaluate higher-priority conditions on every tick.
    template <typename First, typename Second>
    BehaviorStatus BehaviorSequence(First first, Second second)
    {
        const auto status = first();
        return status == BehaviorStatus::Success ? second() : status;
    }

    template <typename First, typename Second>
    BehaviorStatus BehaviorSelector(First first, Second second)
    {
        const auto status = first();
        return status == BehaviorStatus::Failure ? second() : status;
    }
} // namespace ash
