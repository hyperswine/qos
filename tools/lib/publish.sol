# Intent: Publish complete files immediately after a bounded scratch write.
need result = case result of Ok value -> value | Err why -> error "{why}".
writeChunks : Bytes -> (rem : Int | measure rem) -> ByteWriter -> (Result Unit String, ByteWriter) .
writeChunks bytes rem writer =
  if rem <= 0 then (Ok Unit, writer) else
    offset = Bytes.len bytes - rem;
    size = if rem <= 65536 then rem else 65536;
    (result,next) = Stream.writeChunk (unwrap (Bytes.slice offset size bytes)) writer;
    case result of
      Err why -> (Err why, next)
    | Ok _ -> if rem <= 65536 then (Ok Unit, next) else writeChunks bytes (rem - 65536) next.
bytesNow : String -> Bytes -> Unit .
bytesNow path bytes =
  scratch = tempDir "qos-publish"; file = "{scratch}/content";
  writer = need (Stream.openWrite file 65536);
  (written, finalWriter) = writeChunks bytes (Bytes.len bytes) writer;
  _ = need (Stream.closeWrite finalWriter);
  _ = need written;
  _ = need (Fs.copyPublishNow file path 65536 True); Unit.
textNow path text = bytesNow path (need (Utf8.encode text)).
