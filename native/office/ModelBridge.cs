using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Newtonsoft.Json;
using Newtonsoft.Json.Linq;

namespace Wangzai.Office
{
    // Only explicit commands from the local office view can start an HTTP request.
    // No chat history or API credentials are sent through the native pet process.
    internal sealed class ModelBridge : IDisposable
    {
        private sealed class Settings
        {
            public string Name = "", Base = "", Model = "", Key = "";
            public bool Stream = true;

            public Uri Endpoint()
            {
                Uri uri;
                if (!Uri.TryCreate(Base, UriKind.Absolute, out uri) ||
                    (uri.Scheme != "http" && uri.Scheme != "https") || uri.UserInfo != "" ||
                    uri.Fragment != "" || uri.Query != "" || Base.Contains("\\") || Base.Any(char.IsControl))
                    throw new Notice("请填写 HTTP 或 HTTPS 模型地址，不能包含账号、查询参数或片段。");
                string path = uri.GetLeftPart(UriPartial.Path).TrimEnd('/');
                if (uri.AbsolutePath.Trim('/') == "") path += "/v1";
                if (!uri.AbsolutePath.TrimEnd('/').EndsWith("/chat/completions", StringComparison.Ordinal))
                    path += "/chat/completions";
                return new Uri(path, UriKind.Absolute);
            }

            public Settings Updated(JObject input)
            {
                if (input == null) throw new Notice("缺少模型配置。");
                var r = new Settings {
                    Name = ((string)input["name"] ?? "").Trim(),
                    Model = ((string)input["model"] ?? "").Trim(),
                    Base = ((string)input["base"] ?? "").Trim().TrimEnd('/'),
                    Key = ((string)input["key"] ?? "").Trim(),
                    Stream = (bool?)input["stream"] ?? true
                };
                if (r.Model.Length == 0 || r.Model.Length > 512 || r.Model.Any(char.IsControl))
                    throw new Notice("请填写有效的模型 ID。");
                if (r.Base.Length > 2048 || r.Name.Length > 128)
                    throw new Notice("模型地址或名称过长。");
                r.Endpoint();
                if ((bool?)input["clearKey"] == true) r.Key = "";
                else if (r.Key.Length == 0 && r.Base == Base) r.Key = Key;
                if (r.Key.Length > 8192 || r.Key.Any(c => c <= 32 || c > 126))
                    throw new Notice("请检查密钥是否包含空格或非法字符。");
                return r;
            }
        }

        private readonly string file;
        private readonly Action<JObject> post;
        private readonly object configGate = new object();
        private Settings current = new Settings();
        private volatile Pending chat;
        private Pending test;
        private volatile bool closed;
        private bool unreadable;
        public int Version { get; private set; }
        public MemoryService Memory { get; set; }
        internal bool Busy { get { var job = chat; return job != null && !job.Stopped; } }
        internal string Setting(string name) { return name == "model" ? current.Model : current.Base; }
        private sealed class Pending
        {
            public JToken Id;
            public volatile bool Stopped;
            public readonly CancellationTokenSource Cancel = new CancellationTokenSource();
            public void Stop()
            {
                Stopped = true;
                // Some .NET Framework transport cancellation callbacks may do synchronous work.
                Task.Run(() => { try { Cancel.Cancel(); } catch (ObjectDisposedException) {} });
            }
        }

        public ModelBridge(Action<JObject> post, string file = null)
        {
            this.post = post;
            this.file = file ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "Wangzai", "Office", "model.dat");
            if (!File.Exists(this.file)) return;
            try
            {
                var bytes = ProtectedData.Unprotect(File.ReadAllBytes(this.file), null, DataProtectionScope.CurrentUser);
                current = JsonConvert.DeserializeObject<Settings>(Encoding.UTF8.GetString(bytes)) ?? new Settings();
            }
            catch (Exception) { unreadable = true; }
        }

        private void Save(Settings next)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(file));
            var encrypted = ProtectedData.Protect(Encoding.UTF8.GetBytes(JsonConvert.SerializeObject(next)),
                null, DataProtectionScope.CurrentUser);
            string temp = file + "." + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                File.WriteAllBytes(temp, encrypted);
                if (File.Exists(file)) File.Replace(temp, file, null);
                else File.Move(temp, file);
            }
            finally { if (File.Exists(temp)) File.Delete(temp); }
            lock (configGate)
            {
                chat?.Stop();
                current = next;
                unreadable = false;
                Version++;
            }
            Memory?.ConfigurationChanged();
        }

        private void Emit(object data) { if (!closed) post(JObject.FromObject(data)); }

        // Stops requests that carried memories which the user revoked, replaced or cleared.
        internal void Revoke(HashSet<string> running)
        {
            if (running == null) { chat?.Stop(); return; }
            var active = chat;
            if (active != null && running.Contains(active.Id?.ToString()))
            {
                active.Stop();
                if (active.Id?.ToString() != "memory-extract")
                    Emit(new { type = "ai.error", id = active.Id, text = "记忆授权已变更，已停止本次回答。" });
            }
        }

        // One-shot completion for memory extraction. Shares the chat slot so ai.stop also cancels it.
        internal Task<string> Ask(JArray messages, int expectedVersion)
        {
            Settings target;
            var job = new Pending { Id = "memory-extract" };
            lock (configGate)
            {
                if (closed || Version != expectedVersion) throw new Notice("模型配置已变化，请重新提取。");
                if (Busy) throw new Notice("请先等待当前问答结束。");
                target = current;
                chat = job;
            }
            return Task.Run(() => {
                try
                {
                    var text = new StringBuilder();
                    job.Cancel.CancelAfter(TimeSpan.FromSeconds(60));
                    if (job.Stopped) throw new OperationCanceledException();
                    Complete(target, messages, part => text.Append(part), job.Cancel.Token);
                    if (job.Stopped) throw new OperationCanceledException();
                    return text.ToString();
                }
                finally
                {
                    job.Cancel.Dispose();
                    lock (configGate) { if (ReferenceEquals(chat, job)) chat = null; }
                }
            });
        }

        // Calls come from the window thread. Each worker owns an immutable settings snapshot.
        public void Handle(JObject request)
        {
            if (closed || request == null) return;
            string type = request.Value<string>("type");
            JToken id = request["id"];
            try
            {
                switch (type)
                {
                    case "model.save":
                    case "model.get":
                        if (type == "model.save") Save(current.Updated(request["config"] as JObject));
                        Emit(new {
                            type = "model.config", saved = type == "model.save",
                            configVersion = Version,
                            config = new { name = current.Name, @base = current.Base, model = current.Model,
                                stream = current.Stream, hasKey = current.Key.Length > 0 }
                        });
                        if (unreadable) throw new Notice("无法读取已加密的模型设置，请重新配置。");
                        return;
                    case "model.test":
                        var config = current.Updated(request["config"] as JObject);
                        Start(config, new JArray(new JObject { ["role"] = "user", ["content"] = "请只回复 OK。" }), null, null);
                        return;
                    case "ai.send":
                        if (id == null || (id.Type != JTokenType.Integer && id.Type != JTokenType.String))
                            throw new Notice("缺少会话编号。");
                        if (string.IsNullOrEmpty(current.Model)) throw new Notice("请先在设置中配置模型。");
                        JArray messages = request["messages"] as JArray;
                        if (messages == null || messages.Count < 1 || messages.Count > 200) throw new Notice("对话过长，请新建对话。");
                        int length = 0;
                        var safe = new JArray();
                        foreach (JToken item in messages)
                        {
                            string role = (string)item["role"], content = (string)item["content"];
                            if (content == null || !(role == "system" || role == "user" || role == "assistant"))
                                throw new Notice("消息格式无效。");
                            if ((length += content.Length) > 512000) throw new Notice("内容过长，请分段发送。");
                            safe.Add(new JObject { ["role"] = role, ["content"] = content });
                        }
                        var context = request["memoryContext"] as JObject;
                        if (request["memoryContext"] != null && request["memoryContext"].Type != JTokenType.Null &&
                            (context == null || Memory == null)) throw new Notice("无法核实记忆预览，请重新发送。");
                        Start(current, safe, id, context);
                        return;
                    case "ai.stop":
                        var active = chat;
                        if (active != null && JToken.DeepEquals(id, active.Id)) active.Stop();
                        return;
                }
            }
            catch (Exception ex)
            {
                string text = (ex as Notice)?.Message ?? "模型配置处理失败，请检查输入及本地目录权限。";
                if (type == "model.test") Emit(new { type, ok = false, text });
                else if (type == "ai.send") Emit(new { type = "ai.error", id, text });
                else Emit(new { type = "model.error", text });
            }
        }

        private void Start(Settings config, JArray messages, JToken id, JObject memoryContext)
        {
            var job = new Pending { Id = id };
            bool probe = id == null;
            lock (configGate)
            {
                if (probe) { test?.Stop(); test = job; }
                else { chat?.Stop(); chat = job; }
            }
            Task.Run(() => {
                string error = null;
                try
                {
                    job.Cancel.CancelAfter(TimeSpan.FromSeconds(probe ? 45 : 240));
                    // Re-read the store off the window thread, after publishing the
                    // cancellable slot and just before sending to the captured target.
                    if (memoryContext != null)
                    {
                        messages = Memory.Apply(memoryContext, messages, id.ToString());
                        if (messages.Count > 200 || messages.Sum(m => ((string)m["content"]).Length) > 512000)
                            throw new Notice("附带记忆后对话过长，请缩短输入。");
                    }
                    if (job.Stopped) return;
                    Complete(config, messages, part => {
                        if (!probe && !job.Stopped) Emit(new { type = "ai.delta", id, text = part });
                    }, job.Cancel.Token);
                }
                catch (Exception ex)
                {
                    error = job.Cancel.IsCancellationRequested ? "模型响应超时，请稍后重试。" :
                        (ex as MemoryException)?.Message ?? (ex as Notice)?.Message ?? (ex is JsonException ? "响应格式不兼容，请检查模型地址和流式设置。" :
                        "连接中断，请检查服务地址、网络和证书。");
                }
                finally
                {
                    job.Cancel.Dispose();
                    lock (configGate) { if (ReferenceEquals(chat, job)) chat = null; }
                    if (memoryContext != null) Memory?.Finished(id.ToString());
                }
                if (closed || job.Stopped) return;
                if (probe) Emit(new { type = "model.test", ok = error == null, text = error ?? "连接成功，模型已回复。" });
                else Emit(new { type = error == null ? "ai.done" : "ai.error", id, text = error ?? "" });
            });
        }

        private static string Failure(int code)
        {
            if (code >= 300 && code < 400) return "模型地址发生跳转，请填写最终地址。";
            if (code == 401 || code == 403) return "请检查密钥和模型访问权限。";
            if (code == 404) return "找不到接口或模型，请检查地址和模型 ID。";
            if (code == 429) return "请求受限，请检查额度或稍后重试。";
            if (code == 400 || code == 422) return "请求参数不兼容，请检查模型 ID 或关闭流式输出。";
            return "模型请求失败，请检查服务。";
        }

        // This runs on a dedicated worker. Use the Framework response stream
        // directly so an HTTP content wrapper cannot buffer a live SSE response.
        private static void Complete(Settings config, JArray messages, Action<string> delta, CancellationToken token)
        {
            var request = WebRequest.CreateHttp(config.Endpoint());
            request.Method = "POST";
            request.AllowAutoRedirect = false;
            request.AllowReadStreamBuffering = false;
            request.AllowWriteStreamBuffering = false;
            request.UseDefaultCredentials = false;
            request.ServicePoint.Expect100Continue = false;
            request.ContentType = "application/json; charset=utf-8";
            request.Accept = config.Stream ? "text/event-stream, application/json" : "application/json";
            request.ReadWriteTimeout = request.Timeout = 245000;
            if (config.Key.Length != 0) request.Headers[HttpRequestHeader.Authorization] = "Bearer " + config.Key;
            var body = new JObject { ["model"] = config.Model, ["messages"] = messages, ["stream"] = config.Stream };
            byte[] payload = Encoding.UTF8.GetBytes(body.ToString(Formatting.None));
            request.ContentLength = payload.Length;
            using (token.Register(request.Abort))
            {
                token.ThrowIfCancellationRequested();
                using (var output = request.GetRequestStream()) output.Write(payload, 0, payload.Length);
                HttpWebResponse response;
                try { response = (HttpWebResponse)request.GetResponse(); }
                catch (WebException ex) when (ex.Response is HttpWebResponse)
                {
                    response = (HttpWebResponse)ex.Response;
                }
                using (response)
                {
                    int code = (int)response.StatusCode;
                    if (code < 200 || code >= 300) throw new Notice("HTTP " + code + " · " + Failure(code));
                    using (var stream = response.GetResponseStream())
                    using (var reader = new StreamReader(stream, Encoding.UTF8, true, 4096))
                    {
                        var parser = new Reply(delta);
                        int total = 0;
                        string line;
                        while ((line = reader.ReadLine()) != null)
                        {
                            token.ThrowIfCancellationRequested();
                            total += line.Length + 1;
                            if (total > 16*1024*1024) throw new Notice("模型回复过长，请缩小提问范围。");
                            if (parser.Line(line)) return;
                        }
                        parser.End();
                    }
                }
            }
        }

        // Accept ordinary JSON even if a compatible provider ignored stream=true.
        private sealed class Reply
        {
            private readonly Action<string> delta;
            private readonly StringBuilder buffer = new StringBuilder();
            private bool json, replied, finished;
            public Reply(Action<string> delta) { this.delta = delta; }
            public bool Line(string line)
            {
                if (json || line.TrimStart().StartsWith("{", StringComparison.Ordinal) && buffer.Length == 0)
                {
                    json = true;
                    buffer.AppendLine(line);
                }
                else if (line.StartsWith("data:", StringComparison.Ordinal))
                    buffer.AppendLine(line.Substring(5).TrimStart());
                else if (line.Length == 0 && buffer.Length > 0) return Flush();
                return false;
            }
            private bool Flush()
            {
                string text = buffer.ToString().Trim();
                buffer.Clear();
                if (text == "") return false;
                if (text == "[DONE]") { Verify(); return true; }
                JObject response = JObject.Parse(text);
                if (response["error"] != null && response["error"].Type != JTokenType.Null)
                    throw new Notice("服务返回错误，请检查模型和请求参数。");
                var choices = response["choices"] as JArray;
                if (choices == null || choices.Count == 0) return false;
                var choice = choices[0];
                string reason = (string)choice["finish_reason"];
                if (!string.IsNullOrEmpty(reason)) finished = true;
                if (reason == "length") throw new Notice("输出已达到模型长度限制，请缩短输入或分段处理。");
                var message = (choice["delta"] as JObject) ?? (choice["message"] as JObject);
                JToken value = message?["content"];
                string part = value is JArray arr ? string.Concat(arr.OfType<JObject>().Select(p => (string)p["text"]))
                    : (string)value;
                if (!string.IsNullOrEmpty(part)) { replied = true; delta(part); }
                return false;
            }
            private void Verify()
            {
                if (!replied) throw new Notice("模型没有返回正文，请检查模型 ID 和接口格式。");
            }
            public void End()
            {
                if (buffer.Length > 0 && Flush()) return;
                Verify();
                if (!json && !finished) throw new Notice("流式回复意外中断，请重试。");
            }
        }

        public void Dispose()
        {
            closed = true;
            chat?.Stop();
            test?.Stop();
        }
    }
}
