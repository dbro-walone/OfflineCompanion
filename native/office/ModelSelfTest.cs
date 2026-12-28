using System;
using System.Collections.Concurrent;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Newtonsoft.Json.Linq;

namespace Wangzai.Office
{
    // Exercises the production HTTP and credential paths. Only a private local
    // listener and a temporary DPAPI file are used; no configured service is read.
    internal static class ModelSelfTest
    {
        private const string Token = "fake-test-token-only";
        private static void Check(bool ok, string what)
        {
            if (!ok) throw new InvalidOperationException(what);
        }

        private static void Write(Stream s, string data)
        {
            var bytes = Encoding.UTF8.GetBytes(data);
            s.Write(bytes, 0, bytes.Length);
            s.Flush();
        }

        private static Task Serve(TcpListener listener, string path, bool key, Action<Stream> reply)
        {
            return Task.Run(() => {
                using (var peer = listener.AcceptTcpClient())
                using (var stream = peer.GetStream())
                {
                    peer.ReceiveTimeout = 8000;
                    var headers = new StringBuilder();
                    int size = -1;
                    using (var lines = new StreamReader(stream, Encoding.ASCII, false, 1024, true))
                    {
                        Check(lines.ReadLine() == "POST " + path + " HTTP/1.1", "wrong path");
                        for (string line; !string.IsNullOrEmpty(line = lines.ReadLine()); )
                        {
                            headers.AppendLine(line);
                            if (line.StartsWith("Content-Length:", StringComparison.OrdinalIgnoreCase))
                                size = int.Parse(line.Substring(15));
                        }
                        Check(headers.ToString().Contains("Bearer " + Token) == key, "wrong key scope");
                        if (headers.ToString().IndexOf("100-continue", StringComparison.OrdinalIgnoreCase) >= 0)
                            Write(stream, "HTTP/1.1 100 Continue\r\n\r\n");
                        Check(size > 0 && size < 10000, "wrong body length");
                        var body = new char[size];
                        Check(lines.ReadBlock(body, 0, size) == size && new string(body).Contains("local-test"), "missing model");
                        reply(stream);
                    }
                }
            });
        }

        private const string Sse = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nConnection: close\r\n\r\n";
        private const string First = ": keepalive\r\n\r\ndata: {\"choices\":[{\"delta\":{\"content\":\"你好\"}}]}\r\n\r\n";
        private const string Json = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n" +
            "{\"choices\":[{\"message\":{\"content\":\"OK\"}}]}";
        private static JObject Send(string id)
        {
            return new JObject { ["type"] = "ai.send", ["id"] = id,
                ["messages"] = new JArray(new JObject { ["role"] = "user", ["content"] = "hi" }) };
        }

        public static int Run()
        {
            string dir = Path.Combine(Path.GetTempPath(), "wangzai-model-" + Guid.NewGuid().ToString("N"));
            string file = Path.Combine(dir, "test.dat");
            var listener = new TcpListener(IPAddress.Loopback, 0);
            try
            {
                listener.Start();
                var events = new BlockingCollection<JObject>();
                Func<string, JObject> next = expected => {
                    JObject evt;
                    Check(events.TryTake(out evt, 12000), "timeout: " + expected);
                    Check((string)evt["type"] == expected && !evt.ToString().Contains(Token), "unexpected " + evt["type"] + " for " + expected);
                    return evt;
                };
                string url = "http://127.0.0.1:" + ((IPEndPoint)listener.LocalEndpoint).Port;
                var config = new JObject { ["base"] = url, ["model"] = "local-test", ["key"] = Token };
                using (var m = new ModelBridge(events.Add, file))
                {
                    m.Handle(new JObject { ["type"] = "model.save", ["config"] = config });
                    Check((bool)next("model.config")["config"]["hasKey"], "key missing");
                    Check(!Encoding.UTF8.GetString(File.ReadAllBytes(file)).Contains(Token), "plaintext secret");
                    var second = new TcpListener(IPAddress.Loopback, 0);
                    try
                    {
                        second.Start();
                        using (var memory = new MemoryService(_ => { }, new MemoryStore(Path.Combine(dir, "grant.dat"), b => b, b => b),
                            () => m.Version, m.Setting, m.Ask, null, m.Revoke))
                        {
                            m.Memory = memory;
                            memory.Ready("test");
                            memory.ProcessForTest("memory.settings", new JObject { ["enabled"] = true }).GetAwaiter().GetResult();
                            var item = memory.ProcessForTest("memory.save", new JObject { ["draft"] = new JObject {
                                ["kind"] = "habit", ["text"] = "synthetic example", ["allowChat"] = true, ["source"] = "manual" } }).GetAwaiter().GetResult()["item"];
                            var pending = Send("old");
                            var preview = memory.ProcessForTest("memory.preview", new JObject { ["messages"] = pending["messages"],
                                ["configVersion"] = m.Version, ["manual"] = new JArray(item["id"]) }).GetAwaiter().GetResult();
                            pending["memoryContext"] = new JObject { ["v"] = 1, ["previewToken"] = preview["token"],
                                ["selected"] = new JArray(new JObject { ["id"] = item["id"], ["version"] = item["version"] }) };
                            var changed = (JObject)config.DeepClone();
                            changed["base"] = "http://127.0.0.1:" + ((IPEndPoint)second.LocalEndpoint).Port;
                            changed["key"] = "";
                            m.Handle(new JObject { ["type"] = "model.save", ["config"] = changed });
                            next("model.config");
                            m.Handle(pending);
                            Check(((string)next("ai.error")["text"]).Contains("预览") && !listener.Pending() && !second.Pending(),
                                "M07 stale grant must reach neither HTTP destination");
                            m.Handle(new JObject { ["type"] = "model.save", ["config"] = config });
                            next("model.config");
                        }
                    }
                    finally { second.Stop(); }
                }
                using (var m = new ModelBridge(events.Add, file))
                using (var release = new ManualResetEventSlim(false))
                {
                    const string path = "/v1/chat/completions";
                    var server = Serve(listener, path, true, s => {
                        Write(s, Sse + First);
                        Check(release.Wait(9000), "streaming response buffered");
                        Write(s, "data: [DONE]\n\n");
                    });
                    m.Handle(Send("1"));
                    Check((string)next("ai.delta")["text"] == "你好", "SSE decoding");
                    Check(!server.IsCompleted, "model transport buffered the first event until disconnect");
                    release.Set();
                    next("ai.done");
                    server.GetAwaiter().GetResult();

                    release.Reset();
                    server = Serve(listener, path, true, s => {
                        Write(s, Sse + First);
                        Check(release.Wait(9000), "stop");
                    });
                    m.Handle(Send("2"));
                    next("ai.delta");
                    m.Handle(new JObject { ["type"] = "ai.stop", ["id"] = "2" });
                    release.Set();
                    server.GetAwaiter().GetResult();

                    server = Serve(listener, path, true, s => Write(s, Json));
                    m.Handle(Send("3"));
                    Check((string)next("ai.delta")["text"] == "OK", "JSON fallback");
                    next("ai.done");
                    server.GetAwaiter().GetResult();

                    config["base"] = url + "/other";
                    config["key"] = "";
                    config["stream"] = false;
                    server = Serve(listener, "/other/chat/completions", false, s => Write(s, Json));
                    m.Handle(new JObject { ["type"] = "model.test", ["config"] = config });
                    Check((bool)next("model.test")["ok"], "local model probe");
                    server.GetAwaiter().GetResult();

                    server = Serve(listener, path, true, s => Write(s,
                        "HTTP/1.1 302 Found\r\nLocation: /invalid\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"));
                    m.Handle(Send("4"));
                    Check(((string)next("ai.error")["text"]).Contains("302"), "redirect followed");
                    server.GetAwaiter().GetResult();
                }
                Console.WriteLine("PASS: DPAPI, streaming, cancellation, JSON, endpoint scoping and redirects");
                return 0;
            }
            catch (Exception e) { Console.Error.WriteLine(e); return 1; }
            finally
            {
                listener.Stop();
                if (Directory.Exists(dir)) Directory.Delete(dir, true);
            }
        }
    }
}
