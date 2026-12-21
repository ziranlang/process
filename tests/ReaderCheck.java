import ziran.Reader;
import ziran.Values;
public class ReaderCheck {
    public static void main(String[] args) {
        var file = Reader.openRegularFile("README.md");
        var bytes = file.read(2, 2);
        if (!Values.equal(Values.get(bytes, 0), 112)
            || !Values.equal(Values.get(bytes, 1), 114)) {
            throw new RuntimeException("Java regular-file reader");
        }
        file.close();
        file.close();
        System.out.println("PASS: Java owned regular-file reader");
    }
}
