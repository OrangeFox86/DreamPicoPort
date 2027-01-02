// MIT License
//
// Copyright (c) 2022-2026 The DreamPicoPort Contributors
// https://github.com/OrangeFox86/DreamcastControllerUsbPico
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "MockMapleBus.hpp"
#include "MockDreamcastControllerObserver.hpp"
#include "MockDreamcastPeripheral.hpp"
#include "MockMutex.hpp"
#include "MockClock.hpp"
#include "MockUsbFileSystem.hpp"

#include "DreamcastMainNode.hpp"
#include "DreamcastSubNode.hpp"
#include "DreamcastPeripheral.hpp"
#include "dreamcast_constants.h"
#include "EndpointTxScheduler.hpp"

#include <memory>

#include <gtest/gtest.h>
#include <gmock/gmock.h>

using ::testing::_;
using ::testing::Return;
using ::testing::SetArgReferee;
using ::testing::DoAll;
using ::testing::AnyNumber;

class MockedDreamcastSubNode : public DreamcastSubNode
{
    public:
        MockedDreamcastSubNode(
            uint8_t addr,
            const std::shared_ptr<EndpointTxSchedulerInterface>& scheduler,
            const std::shared_ptr<PlayerData>& playerData
        ) :
            DreamcastSubNode(addr, scheduler, playerData)
        {}

        MOCK_METHOD(void,
                    txComplete,
                    (std::shared_ptr<const MaplePacket> packet,
                        std::shared_ptr<const Transmission> tx),
                    (override));

        MOCK_METHOD(void, task, (uint64_t currentTimeUs), (override));

        MOCK_METHOD(void, mainPeripheralDisconnected, (), (override));

        MOCK_METHOD(bool, setConnected, (bool connected, uint64_t currentTimeUs), (override));

        void setConnected(bool connected)
        {
            setConnected(connected, 0);
        }
};

class DreamcastMainNodeOverride : public DreamcastMainNode
{
    public:
        DreamcastMainNodeOverride(
            const std::shared_ptr<MapleBusInterface>& bus,
            const std::shared_ptr<PlayerData>& playerData,
            const std::shared_ptr<PrioritizedTxScheduler>& scheduler
        ) :
            DreamcastMainNode(bus, playerData, scheduler),
            mMockedSubNodes()
        {
            // Swap out the real sub nodes with mocked sub nodes
            mSubNodes.clear();
            uint32_t numSubNodes = DreamcastPeripheral::MAX_SUB_PERIPHERALS;
            mMockedSubNodes.reserve(numSubNodes);
            mSubNodes.reserve(numSubNodes);
            for (uint32_t i = 0; i < numSubNodes; ++i)
            {
                std::shared_ptr<MockedDreamcastSubNode> mockedSubNode =
                    std::make_shared<MockedDreamcastSubNode>(
                        DreamcastPeripheral::subPeripheralMask(i), mEndpointTxScheduler, mPlayerData);
                mMockedSubNodes.push_back(mockedSubNode);
                mSubNodes.push_back(mockedSubNode);
            }
        }

        //! Called from peripheralFactory below so we can test what function code it was called with
        MOCK_METHOD(void, mockMethodPeripheralFactory, (const std::vector<uint32_t>& deviceInfoPayload));

        //! This function overrides the real peripheral factory so that mock peripherals may be
        //! created.
        uint32_t peripheralFactory(const std::vector<uint32_t>& deviceInfoPayload) override
        {
            mPeripherals = mPeripheralsToAdd;
            mockMethodPeripheralFactory(deviceInfoPayload);
            return 0;
        }

        //! Allows the test to check what peripherals the node has
        std::vector<std::shared_ptr<DreamcastPeripheral>>& getPeripherals()
        {
            return mPeripherals;
        }

        std::shared_ptr<EndpointTxSchedulerInterface> getEndpointTxScheduler()
        {
            return mEndpointTxScheduler;
        }

        TransmissionTimeliner& getTransmissionTimeliner()
        {
            return mTransmissionTimeliner;
        }

        //! The mocked nodes set in the constructor
        std::vector<std::shared_ptr<MockedDreamcastSubNode>> mMockedSubNodes;

        //! Allows the test to set what peripherals to add on next call to peripheralFactory()
        std::vector<std::shared_ptr<DreamcastPeripheral>> mPeripheralsToAdd;
};

class MainNodeTest : public ::testing::Test
{
    public:
        //! Sets up the DreamcastMainNode with mocked interfaces
        MainNodeTest() :
            mDreamcastControllerObserver(),
            mMutex(),
            mScreenData(std::make_shared<ScreenData>(mMutex)),
            mPlayerData(std::make_shared<PlayerData>(PlayerData{0, mDreamcastControllerObserver, mScreenData, mClock, mUsbFileSystem})),
            mMapleBus(std::make_shared<MockMapleBus>()),
            mPrioritizedTxScheduler(std::make_shared<PrioritizedTxScheduler>(mMutex2, 0x00)),
            mDreamcastMainNode(mMapleBus, mPlayerData, mPrioritizedTxScheduler)
        {}

    protected:
        MockDreamcastControllerObserver mDreamcastControllerObserver;
        MockMutex mMutex;
        MockMutex mMutex2;
        MockClock mClock;
        MockUsbFileSystem mUsbFileSystem;
        std::shared_ptr<ScreenData> mScreenData;
        std::shared_ptr<PlayerData> mPlayerData;
        std::shared_ptr<MockMapleBus> mMapleBus;
        std::shared_ptr<PrioritizedTxScheduler> mPrioritizedTxScheduler;
        DreamcastMainNodeOverride mDreamcastMainNode;

        void SetUp() override
        {
            EXPECT_CALL(mMutex, lock).Times(AnyNumber());
            EXPECT_CALL(mMutex, unlock).Times(AnyNumber());
            EXPECT_CALL(mMutex, tryLock).Times(AnyNumber()).WillRepeatedly(Return(1));

            EXPECT_CALL(mMutex2, lock).Times(AnyNumber());
            EXPECT_CALL(mMutex2, unlock).Times(AnyNumber());
            EXPECT_CALL(mMutex2, tryLock).Times(AnyNumber()).WillRepeatedly(Return(1));
        }

        void TearDown() override
        {}
};

TEST_F(MainNodeTest, successfulInfoRequest)
{
    // --- MOCKING ---
    EXPECT_CALL(*mMapleBus, isBusy).Times(AnyNumber()).WillRepeatedly(Return(false));
    // The task will process events, and nothing meaningful will be returned
    MapleBusInterface::Status status;
    EXPECT_CALL(*mMapleBus, processEvents(1000000))
        .Times(1)
        .WillOnce(Return(status));
    // Since no peripherals are detected, the main node should do a info request, and it will be successful
    EXPECT_CALL(*mMapleBus,
                write(MaplePacket({.command=COMMAND_DEVICE_INFO_REQUEST,
                                  .recipientAddr=0x20},
                                  (const uint32_t*)NULL,
                                  (uint8_t)0),
                      true, _, _))
        .Times(1)
        .WillOnce(Return(true));
    // All sub node's task functions will be called with the current time
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[0], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[1], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[2], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[3], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[4], task(1000000)).Times(1);

    // --- TEST EXECUTION ---
    mDreamcastMainNode.task(1000000);

    // --- EXPECTATIONS ---
}

TEST_F(MainNodeTest, unsuccessfulInfoRequest)
{
    // --- MOCKING ---
    EXPECT_CALL(*mMapleBus, isBusy).Times(AnyNumber()).WillRepeatedly(Return(false));
    // The task will process events, and nothing meaningful will be returned
    MapleBusInterface::Status status;
    EXPECT_CALL(*mMapleBus, processEvents(1000000))
        .Times(1)
        .WillOnce(Return(status));
    // Since no peripherals are detected, the main node should do a info request, and it will be unsuccessful
    EXPECT_CALL(*mMapleBus,
                write(MaplePacket({.command=COMMAND_DEVICE_INFO_REQUEST,
                                  .recipientAddr=0x20},
                                  (const uint32_t*)NULL,
                                  (uint8_t)0),
                      true, _, _))
        .Times(1)
        .WillOnce(Return(false));
    // All sub node's task functions will be called with the current time
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[0], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[1], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[2], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[3], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[4], task(1000000)).Times(1);

    // --- TEST EXECUTION ---
    mDreamcastMainNode.task(1000000);

    // --- EXPECTATIONS ---
}

TEST_F(MainNodeTest, peripheralConnect)
{
    // --- SETUP ---
    EXPECT_CALL(*mMapleBus, isBusy).Times(AnyNumber()).WillRepeatedly(Return(false));
    // The mocked factory will add a mocked peripheral
    std::shared_ptr<MockDreamcastPeripheral> mockedDreamcastPeripheral =
        std::make_shared<MockDreamcastPeripheral>(0x20, 0, mDreamcastMainNode.getEndpointTxScheduler(), mPlayerData->playerIndex);
    mDreamcastMainNode.mPeripheralsToAdd.push_back(mockedDreamcastPeripheral);
    // This is a bad way to do it, but I need mCurrentTx in TransmissionTimeliner to be set to something
    EXPECT_CALL(*mMapleBus, write).Times(AnyNumber()).WillRepeatedly(Return(true));
    mDreamcastMainNode.getEndpointTxScheduler()->add(
        EndpointTxSchedulerInterface::TransmissionProperties{
            .txTime = 0,
            .command = 123,
            .payload = nullptr,
            .payloadLen = 0,
            .expectResponse = true
        },
        &mDreamcastMainNode
    );
    mDreamcastMainNode.getTransmissionTimeliner().writeTask(0);

    // --- MOCKING ---
    // The task will process events, and status will be returned
    uint32_t data[5] = {0x05002001, 0x00000001, 0, 0, 0};
    MapleBusInterface::Status status;
    status.readBuffer = data;
    status.readBufferLen = 5;
    status.phase = MapleBusInterface::Phase::READ_COMPLETE;
    EXPECT_CALL(*mMapleBus, processEvents(1000000))
        .Times(1)
        .WillOnce(Return(status));
    // The peripheralFactory method should be called with function code 0x00000001
    EXPECT_CALL(mDreamcastMainNode, mockMethodPeripheralFactory(_)).Times(1);
    // No sub peripherals detected (addr value is 0x20 - 0 in the last 5 bits)
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[0], setConnected(false, _)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[1], setConnected(false, _)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[2], setConnected(false, _)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[3], setConnected(false, _)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[4], setConnected(false, _)).Times(1);
    // The peripheral's task function will be called with the current time
    EXPECT_CALL(*mockedDreamcastPeripheral, task(1000000)).Times(1);
    // All sub node's task functions will be called with the current time
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[0], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[1], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[2], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[3], task(1000000)).Times(1);
    EXPECT_CALL(*mDreamcastMainNode.mMockedSubNodes[4], task(1000000)).Times(1);
    // Don't care if write is called
    EXPECT_CALL(*mMapleBus, write).Times(AnyNumber());

    // --- TEST EXECUTION ---
    mDreamcastMainNode.task(1000000);

    // --- EXPECTATIONS ---
}

TEST_F(MainNodeTest, controllerPollsAtOneMillisecond)
{
    mPrioritizedTxScheduler->cancelAll();
    auto playerData = std::make_shared<PlayerData>(PlayerData{
        0, mDreamcastControllerObserver, mScreenData, mClock, mUsbFileSystem, 1000
    });
    DreamcastController controller(
        0x20, 0, mDreamcastMainNode.getEndpointTxScheduler(), playerData);
    controller.task(100000);

    EXPECT_EQ(mPrioritizedTxScheduler->peekNext(100999).getTx(), nullptr);
    auto item = mPrioritizedTxScheduler->peekNext(101000);
    ASSERT_NE(item.getTx(), nullptr);
    EXPECT_EQ(item.getTx()->packet->frame.command, COMMAND_GET_CONDITION);
    mPrioritizedTxScheduler->popItem(item);

    EXPECT_EQ(mPrioritizedTxScheduler->peekNext(101999).getTx(), nullptr);
    EXPECT_NE(mPrioritizedTxScheduler->peekNext(102000).getTx(), nullptr);
    mPrioritizedTxScheduler->cancelAll();
}

TEST_F(MainNodeTest, controllerPollIntervalControlsPromotion)
{
    struct TestCase
    {
        uint32_t intervalUs;
        bool promoted;
    };
    for (const TestCase test : {TestCase{800, true}, TestCase{16667, true},
                                TestCase{16668, false}, TestCase{20000, false}})
    {
        SCOPED_TRACE(test.intervalUs);
        mPrioritizedTxScheduler->cancelAll();
        auto playerData = std::make_shared<PlayerData>(PlayerData{
            0, mDreamcastControllerObserver, mScreenData, mClock, mUsbFileSystem, test.intervalUs
        });
        DreamcastController controller(
            0x20, 0, mDreamcastMainNode.getEndpointTxScheduler(), playerData);
        controller.task(100000);
        EXPECT_EQ(mPrioritizedTxScheduler->peekNext(100000 + test.intervalUs - 1).getTx(), nullptr);
        auto item = mPrioritizedTxScheduler->peekNext(100000 + test.intervalUs);
        ASSERT_NE(item.getTx(), nullptr);
        EXPECT_EQ(item.getTx()->packet->frame.command, COMMAND_GET_CONDITION);
        EXPECT_EQ(item.getTx()->autoRepeatUs, test.intervalUs);
        EXPECT_EQ(item.getTx()->priorityPromotion.has_value(), test.promoted);
        EXPECT_EQ(item.getTx()->priority, test.promoted
            ? PrioritizedTxScheduler::INITIAL_PROMOTION_PRIORITY
            : PrioritizedTxScheduler::MAIN_TRANSMISSION_PRIORITY);
        mPrioritizedTxScheduler->cancelAll();
    }
}

TEST_F(MainNodeTest, controllerDefaultsToSixteenMillisecondPolls)
{
    mPrioritizedTxScheduler->cancelAll();
    DreamcastController controller(
        0x20, 0, mDreamcastMainNode.getEndpointTxScheduler(), mPlayerData);
    controller.task(100000);
    EXPECT_EQ(mPrioritizedTxScheduler->peekNext(115999).getTx(), nullptr);
    ASSERT_NE(mPrioritizedTxScheduler->peekNext(116000).getTx(), nullptr);
    mPrioritizedTxScheduler->cancelAll();
}

TEST_F(MainNodeTest, peripheralDisconnect)
{
    EXPECT_CALL(*mMapleBus, isBusy).Times(AnyNumber()).WillRepeatedly(Return(false));
    std::shared_ptr<MockDreamcastPeripheral> mockedDreamcastPeripheral =
        std::make_shared<MockDreamcastPeripheral>(0x20, 0, mDreamcastMainNode.getEndpointTxScheduler(), mPlayerData->playerIndex);
    mDreamcastMainNode.getPeripherals().push_back(mockedDreamcastPeripheral);
    EXPECT_CALL(*mMapleBus, write).Times(AnyNumber()).WillRepeatedly(Return(true));
    mPrioritizedTxScheduler->cancelAll();
    auto addMain = [&]() {
        return mDreamcastMainNode.getEndpointTxScheduler()->add(
            EndpointTxSchedulerInterface::TransmissionProperties{
                .txTime = 0,
                .command = 123,
                .payload = nullptr,
                .payloadLen = 0,
                .expectResponse = true
            },
            &mDreamcastMainNode
        );
    };
    addMain();
    mPrioritizedTxScheduler->add(
        PrioritizedTxScheduler::TransmissionProperties{
            .priority = PrioritizedTxScheduler::MAIN_TRANSMISSION_PRIORITY,
            .txTime = 0,
            .packet = MaplePacket({.command=123, .recipientAddr=1}),
            .expectResponse = true
        },
        nullptr
    );
    addMain();
    addMain();

    MapleBusInterface::Status idle;
    MapleBusInterface::Status failed;
    failed.phase = MapleBusInterface::Phase::READ_FAILED;
    uint32_t data[] = {0x05000108};
    MapleBusInterface::Status response;
    response.phase = MapleBusInterface::Phase::READ_COMPLETE;
    response.readBuffer = data;
    response.readBufferLen = 1;
    EXPECT_CALL(*mMapleBus, processEvents(_))
        .WillOnce(Return(idle))
        .WillOnce(Return(failed))
        .WillOnce(Return(response))
        .WillOnce(Return(failed))
        .WillOnce(Return(failed));
    for (const auto& subNode : mDreamcastMainNode.mMockedSubNodes)
    {
        EXPECT_CALL(*subNode, task(_)).Times(5);
        EXPECT_CALL(*subNode, mainPeripheralDisconnected()).Times(1);
    }
    EXPECT_CALL(*mockedDreamcastPeripheral, task(_)).Times(4);

    mDreamcastMainNode.task(0);
    mDreamcastMainNode.task(249999);
    ASSERT_EQ(mDreamcastMainNode.getPeripherals().size(), 1);
    mDreamcastMainNode.task(250000);
    mDreamcastMainNode.task(499999);
    ASSERT_EQ(mDreamcastMainNode.getPeripherals().size(), 1);
    mDreamcastMainNode.task(500000);
    EXPECT_TRUE(mDreamcastMainNode.getPeripherals().empty());
}
