// Copyright(c) 2017 POLYGONTEK
// 
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
// 
// http://www.apache.org/licenses/LICENSE-2.0
// 
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#pragma once

#include "Containers/Array.h"
#include "Containers/RingBuffer.h"
#include "Threading/Threading.h"
#include "Platform/PlatformThread.h"
#include <memory>

BE_NAMESPACE_BEGIN

class BE_API TaskWorker {
public:
    virtual ~TaskWorker() = default;

    virtual void                DoWork() = 0;
};

using TaskFunc = void (*)(void *data);

struct Task {
    TaskFunc                    function;
    void *                      data;
    int32_t                     groupId = -1;
};

class BE_API TaskManager {
public:
    explicit TaskManager(int maxTasks);
    TaskManager(const TaskManager &) = delete;
    TaskManager &operator=(const TaskManager &) = delete;
    ~TaskManager();

                                /// Returns number of worker threads.
    uint32_t                    NumThreads() const { return workerThreads.Count(); }

                                /// Starts task worker threads.
    void                        Start(int numThreads = 0);

                                /// Finishes all queued tasks and stops the task worker threads.
    void                        Stop();

                                /// Returns a reusable group ID. Use -1 to submit ungrouped tasks.
    [[nodiscard]] int32_t       CreateGroup();

                                /// Releases an idle group. Fails for invalid IDs or groups with unfinished tasks or waiters.
                                /// After success, discard the ID immediately. A later CreateGroup may return it again.
    bool                        DestroyGroup(int32_t groupId);

                                /// Adds a task with the given task worker object.
                                /// Ownership transfers to the task manager only on successful submission.
                                /// Returns true on success, or false if the task was rejected.
    [[nodiscard]] bool          AddTask(TaskWorker *taskWorker, int32_t groupId = -1, bool withWake = true);

                                /// Adds a task with the given task function.
                                /// Returns true on success, or false if the task was rejected.
    [[nodiscard]] bool          AddTask(TaskFunc function, void *data, int32_t groupId = -1, bool withWake = true);

                                /// Adds a prefix of a strided data array under one queue lock, without growing the queue.
                                /// Returns the number accepted; remaining tasks stay with the caller. Never waits for queue space.
                                /// Data must remain valid until completion. A zero stride passes the same pointer to every task.
    [[nodiscard]] int           AddTasks(TaskFunc function, void *data, int numTasks, size_t dataStride, int32_t groupId = -1, bool withWake = true);

                                /// Adds a task with a lambda function.
                                /// Returns true on success, or false if the task was rejected.
    template <typename Lambda>
    [[nodiscard]] bool          AddTask(Lambda &&lambda, int32_t groupId = -1, bool withWake = true);

                                /// Waits for this group's tasks only. withWake also wakes workers for the shared queue.
    void                        WaitFinish(int32_t groupId, bool withWake = false);
    
                                /// Waits until finishing all tasks.
    void                        WaitFinishAll(bool withWake = false);

                                /// Waits given time (milliseconds) for finishing all tasks in the given group.
                                /// Zero polls for completion. A negative timeout waits indefinitely.
                                /// Returns true if it finished in given time.
                                /// Returns false if a timeout occurs.
    bool                        TimedWaitFinish(int msec, int32_t groupId, bool withWake = false);

                                /// Waits given time (milliseconds) for finishing all tasks.
                                /// Zero polls for completion. A negative timeout waits indefinitely.
                                /// Returns true if it finished in given time.
                                /// Returns false if a timeout occurs.
    bool                        TimedWaitFinishAll(int msec, bool withWake = false);

private:
    struct TaskGroup {
        int32_t                 activeTaskCount = 0;            ///< Queued and running tasks.
        int32_t                 waiterCount = 0;
        int32_t                 nextFreeId = -1;                ///< Links released groups without allocating a separate free list.
        bool                    allocated = true;
        Condition               finishCondition;

        void                    FinishTask();
    };

    bool                        IsGroupAllocated(int32_t groupId) const { return groups.IsValidIndex(groupId) && groups[groupId]->allocated; }
    bool                        CanSubmit(int32_t groupId) const;
    void                        RecordSubmission(int32_t groupId, int count, bool withWake);
    void                        WakeWorkers(int count);
    bool                        WaitForTasks(ScopedLock &lock, TaskGroup &group, int ms, bool withWake);

    bool                        IsTaskEmpty() const { return taskRingBuffer.IsEmpty(); }
    Task                        GetTaskInternal();
    void                        Run();

    static unsigned int         ThreadProc(void *param);

    RingBuffer<Task>            taskRingBuffer;                 ///< Fixed-capacity task queue; submissions never grow it.

    TaskGroup                   allTasks;
    Array<std::unique_ptr<TaskGroup>> groups;                   ///< Group IDs and object addresses survive array growth.
    int32_t                     firstFreeGroupId = -1;
    bool                        stopping = false;

    Array<PlatformThread *>     workerThreads;

    Mutex                       taskMutex;                      ///< Mutex for accessing task list and execution.
    Condition                   taskCondition;                  ///< Condition variable for task execution.
};

template <typename Lambda>
bool BE1::TaskManager::AddTask(Lambda &&lambda, int32_t groupId, bool withWake) {
    if constexpr (std::is_convertible_v<Lambda, TaskFunc>) {
        return AddTask(static_cast<TaskFunc>(lambda), nullptr, groupId, withWake);
    } else if constexpr (std::is_convertible_v<Lambda, TaskWorker *>) {
        return AddTask(static_cast<TaskWorker *>(lambda), groupId, withWake);
    } else {
        using Func = std::decay_t<Lambda>;
        // A function pointer with no arguments also takes this path.
        if constexpr (std::is_pointer_v<Func>) {
            assert(lambda);
            if (!lambda) {
                return false;
            }
        }

        TaskFunc call = [](void *data) {
            // Delete the lambda after the task is executed.
            std::unique_ptr<Func> func(static_cast<Func *>(data));
            (*func)();
        };

        // Keep ownership until the task manager accepts the task.
        std::unique_ptr<Func> func(BE_NEW Func(std::forward<Lambda>(lambda)));
        if (!AddTask(call, func.get(), groupId, withWake)) {
            return false;
        }
        func.release();
        return true;
    }
}

BE_NAMESPACE_END
