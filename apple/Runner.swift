import Foundation
import SwiftUI
import UniformTypeIdentifiers

private let programType = UTType(exportedAs: "org.ziranlang.zx", conformingTo: .data)

private struct Response {
    let output: String
    var document: ZXDocument? = nil
    var library: Data? = nil
    var names: [String] = []
}

private final class Console {
    // A C stream may split a single UTF-8 character across multiple writes.
    private var bytes = Data()

    private func append(_ source: UnsafePointer<CChar>, count: Int) {
        let limit = 256 * 1024
        let length = min(count, limit)
        bytes.append(contentsOf: UnsafeRawBufferPointer(start: source + (count - length), count: length))
        if bytes.count > limit { bytes.removeFirst(bytes.count - limit) }
    }

    func read(_ url: URL) throws -> Data {
        let access = url.startAccessingSecurityScopedResource()
        defer { if access { url.stopAccessingSecurityScopedResource() } }
        return try Data(contentsOf: url)
    }

    func run(_ image: Data, name: String?, arguments: String) throws -> Response {
        var json: UnsafeMutablePointer<CChar>?
        defer { free(json) }
        guard !image.isEmpty else { throw CocoaError(.fileReadCorruptFile) }
        var error = [CChar](repeating: 0, count: 1024)
        let capacity = error.count
        let owner = image as NSData
        var runtime: OpaquePointer?
        let ok = zx_run_console(owner.bytes.assumingMemoryBound(to: UInt8.self), owner.length, 0, name, arguments, &json,
                { context, source, count in
                    guard let context, let source else { return }
                    Unmanaged<Console>.fromOpaque(context).takeUnretainedValue().append(source, count: count)
                }, Unmanaged.passUnretained(self).toOpaque(), &runtime, &error, capacity)
        if let runtime { return Response(output: "", document: ZXDocument(runtime: runtime, image: owner)) }
        var output = String(decoding: bytes, as: UTF8.self)
        if ok == 0 { return Response(output: output + String(cString: error)) }
        if let json {
            let text = String(cString: json)
            if ok == Int32(ZX_EXPORTS) {
                let names = try JSONDecoder().decode([String].self, from: Data(text.utf8))
                return Response(output: names.isEmpty ? "No exports" : "Choose an export and enter a JSON array.",
                                library: image, names: names)
            }
            if !output.isEmpty && !output.hasSuffix("\n") { output += "\n" }
            output += text
        }
        return Response(output: output.isEmpty ? "Finished" : output)
    }
}

#if os(macOS)
private typealias SurfaceAdapter = NSViewRepresentable
#else
private typealias SurfaceAdapter = UIViewRepresentable
#endif

private struct DisplayView: SurfaceAdapter {
    let document: ZXDocument
    let failed: (String) -> Void
    private func update(_ view: ZXSurface) {
        view.failure = failed
        view.document = document
    }
#if os(macOS)
    func makeNSView(context: Context) -> ZXSurface { ZXMakeSurface() }
    func updateNSView(_ view: ZXSurface, context: Context) { update(view) }
    static func dismantleNSView(_ view: ZXSurface, coordinator: ()) { view.document = nil }
#else
    func makeUIView(context: Context) -> ZXSurface { ZXMakeSurface() }
    func updateUIView(_ view: ZXSurface, context: Context) { update(view) }
    static func dismantleUIView(_ view: ZXSurface, coordinator: ()) { view.document = nil }
#endif
}

private struct ProgramWindow: View {
    @State private var document: ZXDocument?
    @State private var selecting = false
    @State private var running = false
    @State private var pending: URL?
    @State private var output = "Open a trusted ZX program."

    @State private var library: Data?
    @State private var names: [String] = []
    @State private var selected = ""
    @State private var arguments = "[]"

    private func run(_ url: URL? = nil) {
        guard !running else { return }
        running = true
        let current = library, name = selected, input = arguments
        Task {
            let result = await Task.detached(priority: .userInitiated) { () -> Response in
                let host = Console()
                do {
                    if let url { return try host.run(host.read(url), name: nil, arguments: "[]") }
                    guard let current else { throw CocoaError(.fileReadUnknown) }
                    return try host.run(current, name: name, arguments: input)
                } catch { return Response(output: error.localizedDescription) }
            }.value
            if url != nil {
                library = result.library
                names = result.names
                selected = names.first ?? ""
                arguments = "[]"
            }
            document = result.document
            output = result.output
            running = false
        }
    }

    var body: some View {
        VStack(alignment: .leading) {
            Button("Open .zx") { selecting = true }
                .keyboardShortcut("o").disabled(running)
            if !names.isEmpty {
                Group {
                    Picker("Export", selection: $selected) {
                        ForEach(names, id: \.self) { Text($0).tag($0) }
                    }
                    TextField("JSON arguments", text: $arguments).textFieldStyle(.roundedBorder)
                    Button("Call") { run() }
                }.disabled(running)
            }
            if let current = document {
                DisplayView(document: current) { message in
                    DispatchQueue.main.async {
                        guard document === current else { return }
                        document = nil
                        output = message
                    }
                }.frame(maxWidth: .infinity, maxHeight: .infinity)
            } else {
                ScrollView {
                    Text(output).font(.system(.body, design: .monospaced))
                        .textSelection(.enabled).frame(maxWidth: .infinity, alignment: .leading)
                }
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
