// Text between Swift and Blood, whose functions take it as an address and a length. bin/vein builds this with the Swift of each extension
// and of an app. A Blood function `(words: [u8], mut out: [u8]) -> u64` is called like this:
//     let answer = "tea".blood { words, n in textOfBlood { widget_line(words, n, $0, $1) } }

extension String {
    func blood<T>(_ body: (UnsafePointer<UInt8>?, Int) -> T) -> T { var s = self; return s.withUTF8 { body($0.baseAddress, $0.count) } }
}
/// The text a function of Blood writes, of which it answers the length; at most `room` bytes.
func textOfBlood(_ room: Int = 4096, _ write: (UnsafeMutablePointer<UInt8>?, Int) -> UInt64) -> String {
    let out = [UInt8](unsafeUninitializedCapacity: room) { b, n in b.initialize(repeating: 0); n = min(Int(write(b.baseAddress, room)), room) }
    return String(decoding: out, as: UTF8.self)
}
