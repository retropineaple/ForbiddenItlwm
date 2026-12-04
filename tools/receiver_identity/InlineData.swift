// SPDX-License-Identifier: MIT
import Foundation
@_silgen_name("EmbeddedFixtureData")
public func fixtureData(_ bytes: UnsafeRawPointer, _ count: Int) -> Data {
    Data(bytes: bytes, count: count)
}
@_silgen_name("EmbeddedFixtureCheck")
public func check(_ data: Data, _ bytes: UnsafeRawPointer, _ count: Int) -> Bool {
    data == Data(bytes: bytes, count: count)
}
@_silgen_name("EmbeddedFixtureConsume")
public func consume(_ data: consuming Data) { withExtendedLifetime(data) {} }
@_silgen_name("EmbeddedFixtureBridge")
public func bridge(_ object: NSData) -> Data { Data._unconditionallyBridgeFromObjectiveC(object) }
