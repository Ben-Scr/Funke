using Funke;

[CreateDataAsset("Bell Run/Bell")]
public sealed class BellSettings : DataAsset
{
    public Audio? Note;
    public float SwingLimit = 85;
    public float Damping = 1;
}
