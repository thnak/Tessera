// The media-player sample: one `Video` with the library controls over a file or an https URL.
// `src`, `muted` and `volume` come from the command line (Player.hpp).
import "./player.css";

export function Player({ src, volume }: { src: string; volume: double }) {
  const [status, setStatus] = useState<string>("Press play.");
  return (
    <View className="page">
      <Video
        src={src}
        label="Movie"
        className="movie"
        fit="contain"
        preload="auto"
        volume={volume}
        onPlayingChange={(e) => setStatus(e.playing ? "Playing" : "Paused")}
        onEnded={() => setStatus("Ended")}
        onError={(e) => setStatus("Error: " + e.code)}
      />
      <Text className="status">{status}</Text>
    </View>
  );
}
