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

#include "Precompiled.h"
#include "Platform/PlatformSystem.h"
#include "Platform/cpuid.h"
#include "SIMD/SIMD.h"
#include "Threading/Threading.h"
#include "Threading/Task.h"

BE_NAMESPACE_BEGIN

TaskManager::TaskManager(int maxTasks) {
    assert(maxTasks > 0);
    taskRingBuffer.Reserve(maxTasks);
}

TaskManager::~TaskManager() {
    Stop();
}

void TaskManager::Start(int numThreads) {
    ScopedLock lock(taskMutex);

    // Return if the threads already started.
    if (!workerThreads.IsEmpty()) {
        return;
    }

    int numLogicalProcessors = PlatformSystem::NumCPUCoresIncludingHyperthreads();
    if (numThreads <= 0) {
        // Get thread count as number of logical processors.
        numThreads = numLogicalProcessors;
    }

    taskRingBuffer.Reset();
    assert(allTasks.activeTaskCount == 0);
    stopping = false;

    workerThreads.Reserve(numThreads);

    for (int i = 0; i < numThreads; i++) {
        workerThreads.Append(PlatformThread::Start(TaskManager::ThreadProc, (void *)this, 0, ThreadPriority::Normal));
    }
}

void TaskManager::Stop() {
    // Set the stopping and wake all the task threads.
    {
        ScopedLock lock(taskMutex);

        // Return if the threads already stopped.
        if (workerThreads.IsEmpty()) {
            return;
        }

        stopping = true;
        taskCondition.Broadcast();
    }

    // Wait until finishing all the task threads.
    PlatformThread::JoinAll(workerThreads.Count(), workerThreads.Ptr());

    {
        ScopedLock lock(taskMutex);

        assert(IsTaskEmpty());
        assert(allTasks.activeTaskCount == 0);

        // The last tasks notified their waiters. Keep the groups alive across restarts
        // since a notified waiter may still be reacquiring taskMutex.
        workerThreads.Clear();
        taskRingBuffer.Reset();
        stopping = false;
    }
}

int32_t TaskManager::CreateGroup() {
    ScopedLock lock(taskMutex);

    if (firstFreeGroupId == -1) {
        return groups.Append(std::unique_ptr<TaskGroup>(BE_NEW TaskGroup));
    }

    const int32_t groupId = firstFreeGroupId;
    TaskGroup &group = *groups[groupId];
    assert(!group.allocated && group.activeTaskCount == 0 && group.waiterCount == 0);

    firstFreeGroupId = group.nextFreeId;
    group.nextFreeId = -1;
    group.allocated = true;
    return groupId;
}

bool TaskManager::DestroyGroup(int32_t groupId) {
    ScopedLock lock(taskMutex);

    if (!IsGroupAllocated(groupId)) {
        return false;
    }

    // A notified waiter still owns its reference until it has reacquired taskMutex.
    TaskGroup &group = *groups[groupId];
    if (group.activeTaskCount != 0 || group.waiterCount != 0) {
        return false;
    }

    group.allocated = false;
    group.nextFreeId = firstFreeGroupId;
    firstFreeGroupId = groupId;
    return true;
}

void TaskManager::TaskGroup::FinishTask() {
    assert(activeTaskCount > 0);

    if (--activeTaskCount == 0) {
        // All waiters on this condition are waiting for the same completion.
        if (waiterCount == 1) {
            finishCondition.Signal();
        } else if (waiterCount > 1) {
            finishCondition.Broadcast();
        }
    }
}

bool TaskManager::CanSubmit(int32_t groupId) const {
    if (stopping || workerThreads.IsEmpty()) {
        BE_ERRLOG("TaskManager: Task manager is not running, submission rejected\n");
        return false;
    }

    if (groupId != -1 && !IsGroupAllocated(groupId)) {
        BE_ERRLOG("TaskManager: Invalid group ID %d, submission rejected\n", groupId);
        return false;
    }
    return true;
}

void TaskManager::WakeWorkers(int count) {
    // 실행할 태스크 수가 워커 수보다 적으면 그 수만큼만 신호를 보낸다.
    if (count < workerThreads.Count()) {
        for (int i = 0; i < count; ++i) {
            taskCondition.Signal();
        }
    } else {
        taskCondition.Broadcast();
    }
}

void TaskManager::RecordSubmission(int32_t groupId, int count, bool withWake) {
    // Publish the accepted count before workers can take any task in this batch.
    allTasks.activeTaskCount += count;
    if (groupId >= 0) {
        groups[groupId]->activeTaskCount += count;
    }

    if (withWake) {
        WakeWorkers(count);
    }
}

bool TaskManager::AddTask(TaskFunc taskFunction, void *data, int32_t groupId, bool withWake) {
    assert(taskFunction);
    if (!taskFunction) {
        return false;
    }

    // Lock to add the task.
    ScopedLock lock(taskMutex);

    if (!CanSubmit(groupId)) {
        return false;
    }

    if (!taskRingBuffer.TryPushBack(Task{ taskFunction, data, groupId })) {
        BE_ERRLOG("TaskManager::AddTask: Task queue is full, task rejected\n");
        return false;
    }

    RecordSubmission(groupId, 1, withWake);
    return true;
}

int TaskManager::AddTasks(TaskFunc taskFunction, void *data, int numTasks, size_t dataStride, int32_t groupId, bool withWake) {
    assert(numTasks >= 0);
    if (numTasks <= 0) {
        return 0;
    }

    assert(taskFunction);
    if (!taskFunction) {
        return 0;
    }

    ScopedLock lock(taskMutex);

    if (!CanSubmit(groupId)) {
        return 0;
    }

    int submittedCount = 0;
    for (; submittedCount < numTasks; ++submittedCount) {
        void *taskData = data ? static_cast<uint8_t *>(data) + static_cast<size_t>(submittedCount) * dataStride : nullptr;
        if (!taskRingBuffer.TryPushBack(Task{ taskFunction, taskData, groupId })) {
            break;
        }
    }

    if (submittedCount > 0) {
        RecordSubmission(groupId, submittedCount, withWake);
    }

    return submittedCount;
}

bool TaskManager::AddTask(TaskWorker *taskWorker, int32_t groupId, bool withWake) {
    assert(taskWorker);
    if (!taskWorker) {
        return false;
    }

    // Lock to add the task.
    ScopedLock lock(taskMutex);

    if (!CanSubmit(groupId)) {
        return false;
    }

    if (!taskRingBuffer.TryPushBack(Task{ nullptr, taskWorker, groupId })) {
        BE_ERRLOG("TaskManager::AddTask: Task queue is full, task rejected\n");
        return false;
    }

    RecordSubmission(groupId, 1, withWake);
    return true;
}

void TaskManager::WaitFinish(int32_t groupId, bool withWake) {
    TimedWaitFinish(-1, groupId, withWake);
}

void TaskManager::WaitFinishAll(bool withWake) {
    TimedWaitFinishAll(-1, withWake);
}

bool TaskManager::TimedWaitFinish(int ms, int32_t groupId, bool withWake) {
    ScopedLock lock(taskMutex);

    if (!IsGroupAllocated(groupId)) {
        return true;
    }
    return WaitForTasks(lock, *groups[groupId], ms, withWake);
}

bool TaskManager::TimedWaitFinishAll(int ms, bool withWake) {
    ScopedLock lock(taskMutex);

    return WaitForTasks(lock, allTasks, ms, withWake);
}

bool TaskManager::WaitForTasks(ScopedLock &lock, TaskGroup &group, int ms, bool withWake) {
    if (group.activeTaskCount == 0) {
        return true;
    }

    if (withWake && !IsTaskEmpty()) {
        WakeWorkers(taskRingBuffer.Count());
    }

    if (ms == 0) {
        return false;
    }

    ++group.waiterCount;

    const bool finished = group.finishCondition.TimedWait(lock, ms, [&group] {
        return group.activeTaskCount == 0;
    });

    --group.waiterCount;

    return finished;
}

Task TaskManager::GetTaskInternal() {
    return taskRingBuffer.PopFront();
}

void TaskManager::Run() {
    Task task;

    while (1) {
        // Lock to get the task.
        {
            ScopedLock lock(taskMutex);

            // Wait for task condition variable.
            taskCondition.Wait(lock, [this] {
                return !IsTaskEmpty() || stopping;
            });

            if (stopping && IsTaskEmpty()) {
                // Exit after all queued tasks have finished when stopping.
                break;
            }

            // Get the task from the ring buffer.
            task = GetTaskInternal();
        }

        // Do the task.
        if (task.function) {
            task.function(task.data);
        } else {
            TaskWorker *taskWorker = reinterpret_cast<TaskWorker *>(task.data);
            taskWorker->DoWork();
            delete taskWorker;
        }

        // Handle task completion
        {
            ScopedLock lock(taskMutex);

            if (task.groupId >= 0) {
                groups[task.groupId]->FinishTask();
            }
            allTasks.FinishTask();
        }
    }
}

unsigned int TaskManager::ThreadProc(void *param) {
    PlatformThread::SetCurrentThreadName("TaskManager::ThreadProc");

    SIMD::SetDenormalFlushMode(true);

    TaskManager *taskManager = reinterpret_cast<TaskManager *>(param);
    taskManager->Run();
    return 0;
}

BE_NAMESPACE_END
