// Procedural surface for the Sori v1 theme builder. Coordinates use a 16:9 canvas
// so the flutes and the cut at the left of the sleeve line up with the first draft.
using System;
using static System.Math;

public static class AfterglowWall
{
    static double Hash(int x, int y)
    {
        unchecked {
            uint m = (uint)x * 0xb03a54d3u + (uint)y * 0x75bb5bedu;
            m = (m ^ (m >> 16)) * 0x7feb352du;
            m = (m ^ (m >> 15)) * 0x846ca68bu;
            return (m ^ (m >> 16)) / 2147483648.0 - 1;
        }
    }

    static double Mix(double a, double b, double t) => a + (b-a)*t;
    static double Smooth(double t) => t*t*(3-2*t);
    static double Ramp(double a, double b, double t) => Smooth(Clamp((t-a)/(b-a), 0, 1));
    static double Bell(double d, double w) => Exp(-d*d/(w*w));
    static byte Channel(double n) => (byte)Clamp(n+.5, 0, 255);

    static double Noise(double x, double y)
    {
        int i = (int)Floor(x), j = (int)Floor(y);
        double f = Smooth(x-i);
        return Mix(Mix(Hash(i,j), Hash(i+1,j), f), Mix(Hash(i,j+1), Hash(i+1,j+1), f), Smooth(y-j));
    }

    static double Grain(double x, double y) =>
        Noise(x/129,y/103)*3.5 + Noise(x/45,y/38)*2.5 + Noise(x/19,y/16)*2.4 +
        Noise(x/8,y/7)*2 + Noise(x/3,y/3)*3 + Noise(x/1.66,y/1.7)*3 +
        Hash((int)x,(int)y)*4 - 12*Ramp(.63,.98,Noise(x*.35+327,y*.4));

    static double Flute(double t)
    {
        t -= Floor(t);
        return 11*Cos(t*2*PI-.85) + 9*Cos(t*4*PI-1.33) + 22*Bell(t-.142,.061) - 22*Bell(t-.83,.15);
    }

    public static byte[] Render(int width, int height)
    {
        const double joint = .118, edge = .861;
        byte[] bgra = new byte[width*height*4];
        for (int y=0; y<height; ++y) {
            double v = (y+.5)/height;
            for (int x=0; x<width; ++x) {
                double u = (x+.5)/width, d = u+.75*v, n = Grain(x,y);
                double sun = (Ramp(.90,1.06,d)-Ramp(1.30,1.44,d))*(.88+.12*Noise(u*19,v*13));
                double r,g,b;
                if (u < edge) {
                    double beam = Ramp(1.077,1.118,d)-Ramp(1.168,1.219,d);
                    double light = Ramp(.40,.99,u)*(sun-.60*beam);
                    double warm = Bell(u-.78,.17)*Bell(v-.08,.65);
                    double reflected = Exp((u-edge)*41)*(.27+v);
                    double baseTone = u*.53+v*.38;
                    r = Mix(40,72,baseTone) + 46*light + 20*warm + 52*reflected;
                    g = Mix(39,68,baseTone) + 43*light + 17*warm + 31*reflected;
                    b = Mix(38,65,baseTone) + 41*light + 13*warm + 13*reflected;
                    n *= .84;
                    if (u<joint) n += -9 + 11*Bell(u-joint,.035) - 14*Bell(u-joint,.007);
                    if (Abs(u-joint)<.0007) (r,g,b,n) = (22,21,20,0);
                    if (Abs(u-.119)<.00035) n += 22;
                } else {
                    // Retain the vertical rhythm but reduce the specular peaks behind durations.
                    double reflected = Exp(-(u-edge)*36), sky = .12+.52*sun+.21*v;
                    r = Mix(31,78,sky) + 53*reflected;
                    g = Mix(30,75,sky) + 36*reflected;
                    b = Mix(30,73,sky) + 19*reflected;
                    n = n*.22 + Noise(x,y*.026)*2 + 13*Bell(u-.956,.041)*sun +
                        Flute((u-edge)*88)*(.52+.22*sun+.10*v);
                }
                if (Abs(u-edge)<.0016) (r,g,b,n) = (24,22,19,0);
                if (Abs(u-edge+.0019)<.00043) (r,g,b,n) = (123,94,61,0);
                n -= 9*Bell(v-.885,.13) + 8*Bell(v-.081,.065);
                // Roll off just the brightest reflections, keeping the shadow grain intact.
                double over = Max(0, .23*r+.72*g+.05*b+n-82);
                n -= over*over/(over+11);
                int i = 4*(x+y*width);
                bgra[i] = Channel(b+n);
                bgra[i+1] = Channel(g+n);
                bgra[i+2] = Channel(r+n);
                bgra[i+3] = 255;
            }
        }
        return bgra;
    }
}
