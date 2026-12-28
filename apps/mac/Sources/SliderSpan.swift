// The slider under a line such as a = 3: from where to where it goes, where it stops, and what it
// writes into the line (docs/07-mac-app.md, section 3, step 22). What the user does with it is in
// SheetModel, and how it looks in SliderRow.swift.
import Foundation

/// A number as it was typed for an end or the step of a slider: 10, 0.5 or 2pi. Its text is what is
/// saved.
struct TypedNumber: Equatable {
    let text: String
    let value: Double
    /// Written with a decimal point, as 0.5 is: then the slider writes decimals, not 1/2.
    let decimal: Bool

    /// Nil if the text is no number, or uses a name of the sheet.
    init?(_ text: String, degrees: Bool) {
        let line = Sheet(TypedSheet(texts: [text], degrees: degrees)).lines[0]
        guard line.kind == .number, line.value.isFinite, abs(line.value) < 1e300,
            !text.contains(where: { "=＝".contains($0) })  // 2+3= can be a line
        else { return nil }
        self.text = text.trimmingCharacters(in: .whitespaces)
        value = line.value
        decimal = line.decimal
    }

    /// A number that the slider needs, but that nobody typed.
    init(_ value: Double, decimal: Bool = false) {
        var plain = "\(value)"  // as few digits as give the number again: 35.0, 1e+20
        if plain.hasSuffix(".0") { plain.removeLast(2) }
        text = (decimal ? nil : Sheet.exactInput(value)) ?? plain
        self.value = value
        self.decimal = decimal
    }

    /// As it is shown: "−10", "2π".
    var label: String {
        if !decimal, let exact = Sheet.exactLabel(value) { return exact }
        let isPlain = text.allSatisfy { $0.isNumber || ".-−".contains($0) }
        return isPlain && text.count <= 9
            ? text.replacingOccurrences(of: "-", with: NumberText.minus)
            : NumberText.short(value, digits: 6)
    }
}

/// What is kept about the slider of a line: its ends and its step.
struct SliderSettings: Equatable {
    /// Nil until the slider is moved or an end is typed: then it is as wide as the value needs.
    var low: TypedNumber?
    var high: TypedNumber?
    /// The user typed one of the ends. Then they stay when another value is typed into the line.
    var isTyped = false
    var step: TypedNumber?

    /// After something is typed into the line.
    var afterTyping: SliderSettings? {
        if isTyped { return self }
        return step == nil ? nil : SliderSettings(step: step)
    }
}

/// The slider as it is shown.
struct SliderSpan: Equatable {
    var low: TypedNumber
    var high: TypedNumber
    var step: TypedNumber?

    /// For a line with this value: the ends that are kept, and wider if the value is outside of
    /// them; or −10 to 10, more for a larger value, and less for a small one, so that 0.05 can be
    /// found again. None for 10^300 and more: the width would be infinite.
    init?(value: Double, decimal: Bool, kept: SliderSettings?) {
        guard abs(value) < 1e300 else { return nil }
        step = kept?.step
        if let low = kept?.low, let high = kept?.high {
            self.low = value < low.value ? TypedNumber(value, decimal: decimal) : low
            self.high = value > high.value ? TypedNumber(value, decimal: decimal) : high
            return
        }
        let size = abs(value)
        let power = size == 0 || (0.1..<10).contains(size) ? 1 : floor(log10(size)) + 1
        let end = pow(10, power)
        low = TypedNumber(-end, decimal: end < 1)
        high = TypedNumber(end, decimal: end < 1)
    }

    var width: Double { high.value - low.value }

    /// What the line gets when the slider is at `value`: the nearest stop, if it goes in steps, or
    /// else a decimal such as 3.71, rounded to a thousandth of the width.
    func text(at value: Double) -> String {
        if let step {
            return stop(min(max(0, ((value - low.value) / step.value).rounded()), lastStop))
        }
        if value <= low.value { return low.text }
        if value >= high.value { return high.text }
        let power = Int(floor(log10(width / 1000)))  // of what the last digit counts
        let text: String
        if (-12...15).contains(power) {
            let unit = pow(10, Double(power))
            text = String(format: "%.*f", max(0, -power), (value / unit).rounded() * unit)
        } else {
            let digits = value == 0 ? 0 : Int(floor(log10(abs(value)))) - power
            text = digits < 0 ? "0" : String(format: "%.*e", min(digits, 15), value)
        }
        // Rounded, a value next to an end such as 2/3 can be outside.
        guard let written = Double(text), written > low.value else { return low.text }
        return written < high.value ? NumberText.trimmed(text) : high.text
    }

    /// One step up or down from `value`: to the next stop, or by a hundredth of the width. Nil at
    /// the end.
    func text(after value: Double, up: Bool) -> String? {
        guard let step else {
            let next = value + (up ? width : -width) / 100
            guard up ? value < high.value : value > low.value else { return nil }
            return text(at: next)
        }
        let place = (value - low.value) / step.value
        let next = up ? floor(place + 1e-9) + 1 : ceil(place - 1e-9) - 1
        return next < 0 || next > lastStop ? nil : stop(next)
    }

    /// Where the slider is that goes back and forth by itself, `seconds` after it was at `start`
    /// (0 at the left end, 1 at the right one). From one end to the other it takes 5 seconds, or
    /// half a second for each stop if there are only a few.
    func place(after seconds: Double, from start: Double) -> Double {
        let sweep = step == nil ? 5 : min(5, (lastStop + 1) / 2)
        let turn = (start + seconds / sweep).truncatingRemainder(dividingBy: 2)
        return low.value + width * (turn <= 1 ? turn : 2 - turn)
    }

    /// How many steps there are from the left end to the last stop.
    var lastStop: Double {
        guard let step else { return 0 }
        let count = width / step.value
        // 2.9999999999999996 steps are 3 steps with a rounding error.
        let isWhole = abs(count - count.rounded()) <= max(1e-9, count * 1e-14)
        return isWhole ? count.rounded() : floor(count)
    }

    /// The text of the stop `k` steps after the left end. The ends are as they were typed.
    private func stop(_ k: Double) -> String {
        guard let step, k > 0 else { return low.text }
        if k == lastStop, abs(low.value + k * step.value - high.value) <= 1e-9 * step.value {
            return high.text
        }
        return Sheet.stepText(
            from: low.value, step: step.value, count: k, decimal: low.decimal || step.decimal)
    }
}
