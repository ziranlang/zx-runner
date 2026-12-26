import Foundation
import SwiftUI
import UniformTypeIdentifiers

private let programType = UTType(exportedAs: "org.ziranlang.zx", conformingTo: .data)

// A C stream may split a single UTF-8 character across multiple writes.
private final class Console {
    private var bytes = Data()

    private func append(_ source: UnsafePointer<CChar>, count: Int) {
        let limit = 256 * 1024
        let length = min(count, limit)
        bytes.append(contentsOf: UnsafeRawBufferPointer(start: source + (count - length), count: length))
        if bytes.count > limit { bytes.removeFirst(bytes.count - limit) }
    }

    func run(_ url: URL) throws -> String {
        let access = url.startAccessingSecurityScopedResource()
        defer { if access { url.stopAccessingSecurityScopedResource() } }
        let image = try Data(contentsOf: url)
        guard !image.isEmpty else { throw CocoaError(.fileReadCorruptFile) }
        var error = [CChar](repeating: 0, count: 1024)
        let capacity = error.count
        let ok = image.withUnsafeBytes { (buffer: UnsafeRawBufferPointer) in
            zx_run_console(buffer.bindMemory(to: UInt8.self).baseAddress, buffer.count,
                { context, source, count in
                    guard let context, let source else { return }
                    Unmanaged<Console>.fromOpaque(context).takeUnretainedValue().append(source, count: count)
                }, Unmanaged.passUnretained(self).toOpaque(), &error, capacity)
        }
        var output = String(decoding: bytes, as: UTF8.self)
        if ok == 0 { output += "\n" + String(cString: error) }
        return output.isEmpty ? "Finished" : output
    }
}

private struct ProgramWindow: View {
    @State private var selecting = false
    @State private var running = false
    @State private var pending: URL?
    @State private var output = "Open a trusted ZX console program."

    private func run(_ url: URL) {
        guard !running else { return }
        running = true
        output = url.lastPathComponent
        Task {
            let result = await Task.detached(priority: .userInitiated) {
                do { return try Console().run(url) }
                catch { return error.localizedDescription }
            }.value
            output = result
            running = false
        }
    }

    var body: some View {
        VStack(alignment: .leading) {
            Button("Open .zx") { selecting = true }
                .keyboardShortcut("o").disabled(running)
            ScrollView {
                Text(output).font(.system(.body, design: .monospaced))
                    .textSelection(.enabled).frame(maxWidth: .infinity, alignment: .leading)
            }
        }
        .padding()
        .fileImporter(isPresented: $selecting, allowedContentTypes: [programType]) { result in
            switch result {
            case .success(let url): run(url)
            case .failure(let error): output = error.localizedDescription
            }
        }
        .onOpenURL { url in
            if url.isFileURL && url.pathExtension.lowercased() == "zx" { pending = url }
        }
        .alert("Run this program?", isPresented: Binding(
            get: { pending != nil && !running }, set: { if !$0 { pending = nil } }
        ), presenting: pending) { url in
            Button("Run") { run(url) }
            Button("Cancel", role: .cancel) {}
        } message: { url in
            Text("Only run \(url.lastPathComponent) if you trust its source.")
        }
    }
}

@main
struct Runner: App {
    var body: some Scene { WindowGroup { ProgramWindow() } }
}
